window.observerSettings = (() => {
  const fields = el('mqttFields'), slot = el('mqttSlot'), importer = el('mqttImport');
  const toggles = ['on','off'];
  const specs = [
    ['iata','IATA code'], ['origin','Observer name'], ['interval','Status interval (minutes)'],
    ['status','Publish status',toggles], ['rx','Capture received packets',toggles],
    ['own','Post own messages',toggles], ['tx','Capture transmissions',['off','advert','on']], ['packets','Publish packet records',toggles],
    ['raw','Publish separate raw records',toggles], ['@enabled','Broker enabled',toggles],
    ['@server','Broker address'], ['@port','Broker port'], ['@qos','Publish QoS',['auto','0']],
    ['@topic','Topic template'], ['@username','Username'], ['@password','Password'],
    ['@audience','JWT audience'], ['@token','Topic token'], ['@owner','Owner public key'], ['@email','Email']
  ];
  const inputs = {}, clear = {}, secret = new Set(['@password','@token']);
  let original = {}, revision = 0;
  for (const [key,title,options] of specs) {
    const label = element('label',title), input = document.createElement(options ? 'select' : 'input');
    input.name = key;
    if (options) for (const v of options) input.add(new Option(v,v));
    else if (secret.has(key)) { input.type='password'; input.placeholder='Leave blank to keep'; input.autocomplete='new-password'; }
    else if (key==='interval' || key==='@port') { input.type='number'; input.min=1; input.max=key==='interval'?60:65535; input.required=true; }
    else if (key==='iata') { input.maxLength=3; input.pattern='[a-zA-Z0-9]{3}'; }
    label.append(input); fields.append(label); inputs[key]=input;
    if (secret.has(key)) {
      const choice=element('label','Clear saved '+title.toLowerCase()), box=document.createElement('input');
      box.type='checkbox'; choice.prepend(box); fields.append(choice); clear[key]=box;
      box.onchange=()=>{input.disabled=box.checked; if(box.checked) input.value='';};
    }
  }
  const ctl = key => key[0]==='@' ? 'mqtt'+slot.value+'.'+key.slice(1) : 'mqtt.'+key;
  async function read(keys) {
    const replies = [];
    for (let i=0;i<keys.length;i+=8) replies.push(...(await api('',{commands:keys.slice(i,i+8).map(k=>'get '+k)})).replies);
    return replies;
  }
  function reset() {
    revision++; original={}; importer.disabled=fields.disabled=true; importer.value='';
    for (const key of secret) { inputs[key].value=''; inputs[key].disabled=false; clear[key].checked=false; }
    el('mqttStatus').textContent='';
  }
  async function status() {
    const rev=revision, lines=await read(['mqtt.status',ctl('@status'),ctl('@diag')]);
    if(rev===revision && tab==='settings') el('mqttStatus').textContent=lines.join(' · ');
  }
  async function open(gen=generation) {
    reset(); const rev=revision;
    const {slots}=await api('/observer');
    if(gen!==generation || rev!==revision) return;
    if(slot.options.length!==slots) slot.replaceChildren(...Array.from({length:slots},(_,i)=>new Option('Broker '+(i+1),i+1)));
    const keys=specs.map(s=>s[0]).filter(k=>!secret.has(k));
    const replies=await read(keys.map(k=>ctl(k==='status'?'status.enabled':k==='@server'?'@uri':k)));
    if(gen!==generation || rev!==revision) return;
    keys.forEach((k,i)=>{ inputs[k].value=['not set','not configured'].includes(replies[i])?'':replies[i]; });
    for(const [k] of specs) original[k]=inputs[k].value;
    importer.disabled=fields.disabled=false; await status();
  }
  function loadPreset(text) {
    // Accept the scalar TCP/TLS observer preset used by meshcoretomqtt.
    const values={}, sections=new Set(); let section='';
    for (let line of text.replace(/^\uFEFF/,'').split(/\r?\n/)) {
      line=line.trim(); if(!line || line.startsWith('#')) continue;
      const header=line.match(/^(\[\[broker\]\]|\[broker\.(?:tls|auth|topics)\])\s*(?:#.*)?$/);
      if(header) { section=header[1].replace(/[\[\]]/g,''); if(sections.has(section)) throw Error('Choose a single broker preset'); sections.add(section);continue; }
      const m=line.match(/^([a-z_]+)\s*=\s*("(?:[^"\\]|\\.)*"|'[^']*'|true|false|\d+)\s*(?:#.*)?$/);
      if(!section || !m) throw Error('Unsupported TOML preset syntax');
      const k=section+'.'+m[1]; if(Object.hasOwn(values,k)) throw Error('Duplicate preset setting '+k);
      values[k]=m[2].startsWith("'")?m[2].slice(1,-1):JSON.parse(m[2]);
    }
    const v=k=>values['broker.'+k];
    const allowed='name enabled server port transport keepalive qos retain tls.enabled tls.verify auth.method topics.packets topics.status'.split(' ');
    if(Object.keys(values).some(k=>!allowed.includes(k.slice(7))) || typeof v('enabled')!=='boolean' ||
       v('transport')!=='tcp' || v('tls.enabled')!==true || v('tls.verify')!==true ||
       v('auth.method')!=='none' || v('keepalive')!==60 || v('qos')!==0 || v('retain')!==false ||
       typeof v('server')!=='string' || !/^[\w.-]+$/.test(v('server')) ||
       !Number.isInteger(v('port')) || v('port')<1 || v('port')>65535) throw Error('Expected a verified TLS, anonymous, QoS 0 TCP preset');
    const packets=v('topics.packets'), statusTopic=v('topics.status');
    if(typeof packets!=='string' || !packets.endsWith('/packets') || statusTopic!==packets.slice(0,-7)+'status') throw Error('Packet and status topics must share a prefix');
    const topic=packets.slice(0,-7).replaceAll('{IATA}','{iata}').replaceAll('{PUBLIC_KEY}','{device}')+'{type}';
    const valuesToSet={'@enabled':v('enabled')?'on':'off','@server':'mqtts://'+v('server'),'@port':v('port'),
      '@qos':'0','@topic':topic,'@username':'','@audience':'','@owner':'','@email':'','@password':'','@token':'',
      status:'on',packets:'on',raw:'off',rx:'on'};
    for(const [k,val] of Object.entries(valuesToSet)) inputs[k].value=val;
    for(const k of secret) { clear[k].checked=true; clear[k].onchange(); }
  }
  importer.onchange=()=>action(async()=>{
    const f=importer.files[0],rev=revision;
    if (!f || f.size>16384 || fields.disabled) throw Error('Choose a broker preset up to 16 KiB');
    const text=await f.text(); if(rev!==revision || tab!=='settings') return;
    loadPreset(text); notify('Preset loaded. Check the IATA code and save.');
  });
  slot.onchange=()=>action(()=>open());
  el('mqttRefresh').onclick=()=>action(status);
  form('mqttSettings',async()=>{
    if(fields.disabled) return;
    const changes=specs.filter(([k])=> inputs[k].value!==original[k] || clear[k]?.checked);
    await api('/observer',{commands:changes.map(([k])=>'set '+ctl(k)+' '+inputs[k].value)});
    notify('Observer settings saved.'); await open();
  });
  return {open,reset};
})();
