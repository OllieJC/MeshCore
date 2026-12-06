window.packetLogs = (() => {
  const picker = el('logFile'), text = el('logText'), download = el('logDownload');
  const level = el('logLevel'), save = el('logLevelSave');
  let savedLevel, levelRevision = 0;
  const pageSize = 4096;
  let revision = 0, files = [], selected, page = 0;
  function current(token) { return tab === 'logging' && revision === token; }

  async function readRange(file,start,end,token) {
    const chunks = [];
    for (let offset = start; offset < end && current(token);) {
      const data = await api('/logs',{id:file.id,offset});
      if (!data.count || data.size < file.size) throw Error('Log changed. Refresh the file list.');
      chunks.push(data.text.slice(0,end-offset));
      offset += data.count;
    }
    return chunks.join('');
  }
  async function display(number) {
    const token = ++revision;
    selected = files.find(f => String(f.id) === picker.value);
    const pages = selected ? Math.max(1,Math.ceil(selected.size/pageSize)) : 0;
    page = number === undefined ? pages-1 : Math.max(0,Math.min(pages-1,number));
    el('logOlder').disabled = page <= 0;
    el('logNewer').disabled = page >= pages-1;
    el('logPage').textContent = pages ? 'Page '+(page+1)+' of '+pages : '';
    text.textContent = selected ? 'Loading…' : 'No captured packets yet.';
    download.disabled = true;
    if (!selected) return;
    try {
      // Include the boundary bytes so an entry crossing pages appears once and in full.
      const start = page*pageSize, from = Math.max(0,start-1);
      const boundary = Math.min(selected.size,start+pageSize);
      let end = boundary;
      let block = await readRange(selected,from,end,token);
      while (current(token) && end < selected.size && !block.includes('\n',boundary-from-1)) {
        const next = Math.min(selected.size,end+768);
        block += await readRange(selected,end,next,token);
        end = next;
      }
      if (!current(token)) return;
      const first = start ? block.indexOf('\n')+1 : 0;
      const last = boundary < selected.size ? block.indexOf('\n',boundary-from-1)+1 : block.length;
      text.textContent = block.slice(first,last || undefined);
      text.scrollTop = page === pages-1 ? text.scrollHeight : 0;
      download.disabled = false;
    } catch (error) {
      if (current(token)) text.textContent = error.message;
    }
  }
  async function open() {
    ++revision;
    const token = ++levelRevision;
    level.disabled = save.disabled = true;
    download.disabled = true;
    const result = await api('/logs');
    if (tab !== 'logging' || levelRevision !== token) return;
    const previous = picker.value;
    savedLevel = level.value = result.level;
    level.disabled = false;
    files = result.files;
    picker.replaceChildren(...files.map(f => new Option(
      (f.id ? 'Log '+f.id : 'Ad-hoc log')+' · '+f.size.toLocaleString()+' bytes', String(f.id))));
    if (files.some(f => String(f.id) === previous)) picker.value = previous;
    picker.disabled = !files.length;
    el('logMode').textContent = result.mode === 'always' ? 'Always logging' :
      'Ad-hoc logging · '+(result.active ? 'capturing' : 'stopped');
    if (result.errors) el('logMode').textContent += ' · '+result.errors+' failed writes since boot';
    await display();
  }
  level.onchange = () => { save.disabled = level.value === savedLevel; };
  save.onclick = () => action(async () => {
    const token = levelRevision;
    level.disabled = save.disabled = true;
    try {
      const result = await api('/logs',{level:level.value});
      if (levelRevision === token && tab === 'logging') savedLevel = result.level;
    } finally {
      if (levelRevision === token && tab === 'logging') {
        level.value = savedLevel;
        level.disabled = false;
      }
    }
  });
  picker.onchange = () => action(() => display());
  el('logRefresh').onclick = () => action(open,el('logRefresh'));
  el('logOlder').onclick = () => action(() => display(page-1));
  el('logNewer').onclick = () => action(() => display(page+1));
  download.onclick = () => action(async () => {
    const token = revision, file = selected;
    const content = await readRange(file,0,file.size,token);
    if (!current(token)) return;
    const url = URL.createObjectURL(new Blob([content],{type:'text/plain'}));
    const link = document.createElement('a');
    link.href = url; link.download = 'packet-log-'+(file.id || 'adhoc')+'.txt';
    link.click();
    setTimeout(() => URL.revokeObjectURL(url),1000);
  },download);
  return {open};
})();
