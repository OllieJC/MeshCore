'use strict';
let offset = 0, poll;
const mapDefaults = {
  maplibreCdn:'https://unpkg.com/maplibre-gl@^6.20.0/dist/',
  lightStyle:'https://tiles.openfreemap.org/styles/bright',
  darkStyle:'https://tiles.openfreemap.org/styles/dark'
};
function readMapPrefs() {
  try { return JSON.parse(localStorage.getItem('contactMap')) || {}; } catch { return {}; }
}
let mapPrefs = readMapPrefs();
let contactRequest = 0;
const contactPages = new Map();
function mapUrl(key, value) {
  const url = new URL(value || mapDefaults[key]);
  if (!['https:', 'http:'].includes(url.protocol) || url.username || url.password)
    throw Error('Enter an HTTP or HTTPS map URL without login credentials.');
  if (key !== 'maplibreCdn') return url.href;
  if (url.search || url.hash) throw Error('Enter a CDN directory URL without a query or fragment.');
  return url.href.replace(/\/?$/, '/');
}
const systemDark = matchMedia('(prefers-color-scheme: dark)');
function mapScheme() {
  const mode = document.documentElement.dataset.theme;
  return mode==='auto' ? (systemDark.matches ? 'dark' : 'light') : mode;
}
function mapTheme() {
  const scheme = mapScheme(), key = scheme==='dark' ? 'darkStyle' : 'lightStyle';
  return {scheme,style:mapUrl(key,mapPrefs[key])};
}
function updateMapStyle() {
  el('mapFrame')?.contentWindow.postMessage({type:'style',...mapTheme()},'*');
}
systemDark.addEventListener('change',updateMapStyle);
const deviceTypes = [
  {label:'Device',color:'#667085'},
  {label:'User',plural:'Users',color:'#0072b2'},
  {label:'Repeater',plural:'Repeaters',color:'#d55e00'},
  {label:'Room server',plural:'Room servers',color:'#9954a5'},
  {label:'Sensor',plural:'Sensors',color:'#008562'}
];
function bindNodeFilters(id,onChange) {
  const form = el(id);
  form.append(el('filterFields').content.cloneNode(true));
  const {kind,query,clear} = form.elements;
  for (const [i,type] of deviceTypes.entries()) if (type.plural) kind.add(new Option(type.plural,i));
  kind.add(new Option('Favourites','fav'),1);
  const filters = {
    kind:'', name:'',
    matches(p) {
      const selected = this.kind==='fav' ? p.favourite : !this.kind || Number(this.kind)===p.type;
      return selected && (!this.name || (p.name || '').toLowerCase().includes(this.name));
    },
    reset() { form.reset(); this.kind=''; this.name=''; }
  };
  function apply() {
    filters.kind=kind.value; filters.name=query.value.trim().toLowerCase();
    action(onChange);
  }
  form.onsubmit=e=>{e.preventDefault(); apply();};
  kind.onchange=apply;
  clear.onclick=()=>{filters.reset(); action(onChange);};
  return filters;
}
function contactRow(p) {
  const row = document.createElement('div'); row.className = 'record';
  const hash = element('small',p.id); hash.className = 'detail';
  const name = document.createElement('strong'); name.append(contactName(p));
  row.append(name,element('small',(deviceTypes[p.type] || deviceTypes[0]).label),hash);
  if (canOpenChat(p)) {
    const link = element('a','Message'); link.href = '#chat';
    link.onclick = event => { event.preventDefault(); action(()=>selectTab('chat',p)); };
    hash.append(link);
  }
  if (Number.isFinite(p.lat) && Number.isFinite(p.lon)) {
    const location = element('small',p.lat.toFixed(6)+', '+p.lon.toFixed(6));
    location.className = 'detail';
    if (mapPrefs.enabled !== false) {
      const link = element('a','Open in map'); link.href = '#map';
      link.onclick = event => {
        event.preventDefault();
        action(()=>selectTab('map',p));
        tabs.find(b=>b.dataset.tab==='map').focus();
      };
      location.append(link);
    }
    row.append(location);
  }
  return row;
}
async function contactPage(start,filters) {
  const page = await api('/contacts',{offset:start,...filters});
  if (page.next !== -1 && page.next <= start) throw Error('Invalid contacts cursor');
  return page;
}
async function readContacts() {
  const seq = ++contactRequest, gen = generation;
  const kind = listFilters.kind, filters = kind==='fav' ? {favourite:true} : kind ? {type:Number(kind)} : {};
  const list = el('people');
  el('more').hidden = true;
  if (!offset) list.textContent = 'Loading contacts…';
  do {
    const key = kind+':'+offset;
    const page = contactPages.get(key) || await contactPage(offset,filters);
    if (generation !== gen || seq !== contactRequest) return;
    contactPages.set(key,page);
    const matches = page.contacts.filter(p=>listFilters.matches(p));
    if (matches.length) {
      if (!list.children.length) list.replaceChildren();
      list.append(...matches.map(contactRow));
    }
    offset = page.next;
  } while (listFilters.name && offset !== -1);
  if (!list.children.length) list.textContent = 'No matching contacts.';
  el('more').hidden = offset === -1;
}
function schedule() {
  clearTimeout(poll);
  if (tab !== 'chat' || document.hidden || !state) return;
  const gen = generation;
  poll = setTimeout(async () => {
    await action(async () => { const data = await api('/messages',chatCursor()); if (generation === gen) receiveChat(data); });
    if (generation === gen) schedule();
  },12000);
}
let refreshMapPins, mapView;
function closeMap() { refreshMapPins=mapView=null; el('mapHost').replaceChildren(); }
function mapFeature(p) {
  const {label,color} = deviceTypes[p.type] || deviceTypes[0];
  return {type:'Feature',geometry:{type:'Point',coordinates:[p.lon,p.lat]},
    properties:{id:p.id,name:p.name || p.id,type:label,color}};
}
async function showMap(gen,focusedContact) {
  el('mapStatus').textContent = 'Loading contacts…';
  if (focusedContact) mapFilters.reset();
  const base = mapUrl('maplibreCdn',mapPrefs.maplibreCdn);
  const frame = document.createElement('iframe');
  frame.id='mapFrame'; frame.title='Map of contacts'; frame.setAttribute('sandbox','allow-scripts allow-popups');
  const loaded = new Promise(resolve=>frame.addEventListener('load',resolve,{once:true}));
  frame.srcdoc='<!doctype html><html data-theme="'+mapScheme()+'"><meta charset="utf-8">'+el('mapDocument').innerHTML+'</html>';
  el('mapHost').replaceChildren(frame);
  await loaded;
  if (generation !== gen) return;
  updateMapStyle();

  let contacts=focusedContact ? [focusedContact] : [], stored, initialized=false;
  function renderPins() {
    const features=contacts.filter(p=>mapFilters.matches(p)).map(mapFeature);
    const message=initialized ? {type:'contacts',features} : {type:'init',base,...mapTheme(),features};
    frame.contentWindow.postMessage(message,'*');
    initialized=true;
    if (stored!==undefined) el('mapStatus').textContent='Showing '+features.length+' node'+(features.length===1?'':'s')+' out of '+stored+' stored';
  }
  let pendingFocus;
  mapView={
    focus(p) {
      if (!initialized || !contacts.some(c=>c.id===p.id && c.lat===p.lat && c.lon===p.lon && mapFilters.matches(c))) return false;
      pendingFocus=p;
      frame.contentWindow.postMessage({type:'focusPin',id:p.id},'*');
      return true;
    },
    message(data) {
      if (data?.type==='openContact') {
        const p=contacts.find(c=>c.id===data.id && mapFilters.matches(c));
        if (p) openContactCard(p);
      } else if (data?.type==='missingPin' && pendingFocus && data.id===pendingFocus.id) {
        action(()=>selectTab('map',pendingFocus));
      }
    },
    update(id,contact,total) {
      if (stored===undefined) return false;
      contacts=contacts.filter(c=>c.id!==id);
      if (contact && Number.isFinite(contact.lat) && Number.isFinite(contact.lon)) contacts.push(contact);
      if (Number.isInteger(total)) stored=total;
      renderPins(); return true;
    }
  };
  refreshMapPins=()=>{if (initialized) renderPins();};
  if (focusedContact) renderPins();
  const located = [];
  let next = 0;
  do {
    const page = await contactPage(next,{gps:true});
    if (generation !== gen) return;
    located.push(...page.contacts);
    next = page.next;
    if (next===-1) stored=page.total;
  } while (next !== -1);
  contacts=located;
  renderPins();
}
window.addEventListener('message',event=>{
  if (event.source && event.source===el('mapFrame')?.contentWindow) mapView?.message(event.data);
});
function updateMapFields() {
  const hidden = el('mapSources').hidden = !el('mapEnabled').checked;
  for (const key of Object.keys(mapDefaults)) el(key).disabled = hidden;
}
function bindSocial() {
  bindChat(); bindContactCard();
  document.addEventListener('visibilitychange',schedule);
  el('mapEnabled').onchange=updateMapFields;
  form('mapPrefs',async()=>{
    const next={enabled:el('mapEnabled').checked};
    for (const key of Object.keys(mapDefaults)) {
      next[key] = mapUrl(key,next.enabled ? el(key).value.trim() : mapPrefs[key]);
      el(key).value = next[key];
    }
    localStorage.setItem('contactMap',JSON.stringify(next)); mapPrefs=next;
    syncSettingsVisibility(); el('notice').textContent='Map settings saved in this browser.';
  });
  listFilters=bindNodeFilters('contactFilters',()=>{offset=0; return readContacts();});
  mapFilters=bindNodeFilters('mapFilters',()=>refreshMapPins?.());
  for (const type of deviceTypes) {
    const item=element('span',''), dot=document.createElement('i');
    dot.style.setProperty('--pin',type.color);
    item.append(dot,type.label);
    el('mapKey').append(item);
  }
  el('more').onclick = () => action(readContacts,el('more'));
}
let listFilters, mapFilters;
window.socialViews = {
  bind: bindSocial, theme: updateMapStyle,
  reset() {
    this.leave(); closeContactCard(); clearChatSession();
    listFilters.reset(); mapFilters.reset(); offset = 0;
    el('people').replaceChildren(); el('join').reset(); el('compose').reset();
  },
  leave() { clearTimeout(poll); closeMap(); contactPages.clear(); },
  visibility(companion) {
    for (const b of tabs.filter(b => ['chat','contacts'].includes(b.dataset.tab))) b.hidden = !companion;
    tabs.find(b=>b.dataset.tab==='map').hidden = !companion || mapPrefs.enabled === false;
    el('mapSettings').hidden = !companion;
  },
  async select(id,gen,focusedContact) {
    if (id === 'chat') {
      openChat(focusedContact);
      try {
        const data = await api('/chat',chatCursor());
        if (generation === gen) receiveChat(data);
      } finally { if (generation === gen) schedule(); }
    }
    if (id === 'contacts') { offset = 0; await readContacts(); }
    if (id === 'map') {
      try { await showMap(gen,focusedContact); } catch (error) { if (gen === generation) el('mapStatus').textContent=error.message; }
    }
    if (id === 'settings') {
      el('mapEnabled').checked = mapPrefs.enabled !== false;
      for (const key of Object.keys(mapDefaults)) el(key).value = mapPrefs[key] || mapDefaults[key];
      updateMapFields();
    }
  }
};
