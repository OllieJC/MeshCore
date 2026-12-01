'use strict';
let currentCard = null;
const pendingTelemetry = new Set();

function telemetryKey(id) { return 'meshTelemetry.'+state.nodeId+'.'+id; }
function cachedTelemetry(id) {
  if (!id) return;
  try {
    const saved = JSON.parse(localStorage.getItem(telemetryKey(id)));
    if (Number.isFinite(saved?.at) && Array.isArray(saved.sensors) &&
        (saved.packet === undefined || typeof saved.packet === 'string') &&
        (saved.undecoded == null || typeof saved.undecoded === 'string') &&
        (saved.sensors.length || saved.packet) &&
        saved.sensors.every(s=>typeof s?.name === 'string' && s.value != null)) return saved;
  } catch {}
}
async function refreshTelemetry(entry) {
  const id = entry.person.id, key = telemetryKey(id), epoch = sessionEpoch;
  if (pendingTelemetry.has(key)) return;
  pendingTelemetry.add(key);
  renderContactCard(entry);
  let saved, note = '';
  try {
    const request = {action:'telemetry',id};
    const read = () => api('/contact',request,AbortSignal.timeout(10000));
    let reply = await read();
    if (!Number.isInteger(reply.tag)) throw Error('Telemetry request unavailable');
    request.tag = reply.tag;
    do {
      await new Promise(resolve=>setTimeout(resolve,1500));
      if (epoch !== sessionEpoch) return;
      reply = await read();
    } while (reply.tag === request.tag);
    if (!Array.isArray(reply.sensors) || !reply.packet) throw Error('Incomplete telemetry reply');
    saved = {at:Date.now(),sensors:reply.sensors,packet:reply.packet,undecoded:reply.undecoded};
    try { localStorage.setItem(key,JSON.stringify(saved)); }
    catch { note = 'Readings received. Browser storage is unavailable.'; }
  } catch (error) { note = error.message; }
  finally {
    pendingTelemetry.delete(key);
    if (currentCard?.person.id === id && telemetryKey(id) === key) {
      if (epoch === sessionEpoch) {
        if (saved) currentCard.telemetry = saved;
        currentCard.note = note;
      }
      renderContactCard(currentCard);
    }
  }
}

function canOpenChat(person) {
  return !!person.id && (person.type === 1 || person.type === 3);
}
function contactName(person) {
  const button = element('button',person.name || person.id);
  button.type = 'button'; button.className = 'contactName';
  button.setAttribute('aria-haspopup','dialog');
  button.onclick = ()=>openContactCard(person);
  return button;
}
function closeContactCard() {
  openHeardHash = null;
  currentCard = null;
  if (el('contactCard').open) el('contactCard').close();
  for (const id of ['cardTitle','cardDetails','cardActions','cardStatus']) el(id).replaceChildren();
}
async function openContactCard(person) {
  openHeardHash = null;
  const entry = {person,stored:false,busy:false,telemetry:cachedTelemetry(person.id),note:'Loading contact…'};
  currentCard = entry;
  renderContactCard(entry);
  const dialog = el('contactCard');
  if (!dialog.open) dialog.showModal();
  try {
    const data = await api('/contact',person.id ? {id:person.id} : {name:person.name});
    if (currentCard !== entry) return;
    entry.stored = !!data.contact;
    if (data.contact) {
      entry.person = data.contact;
      if (!person.id) entry.telemetry = cachedTelemetry(data.contact.id);
      entry.note = person.id ? '' : 'Matched by display name. Channel messages carry no sender key.';
    } else {
      entry.person = {name:person.name,id:person.id};
      entry.note = data.ambiguous ? 'Several stored contacts share this name.' :
        person.id ? 'This contact is no longer stored on the node.' : 'No stored contact matches this name.';
    }
  } catch (error) {
    if (currentCard !== entry) return;
    entry.note = error.message;
  }
  renderContactCard(entry);
}
function cardButton(label, fn, disabled = false) {
  const button = element('button',label);
  button.type = 'button'; button.disabled = disabled; button.onclick = fn;
  return button;
}
function renderContactCard(entry) {
  const p = entry.person, details = el('cardDetails'), actions = el('cardActions');
  el('cardTitle').textContent = p.name || 'Contact';
  details.replaceChildren(); actions.replaceChildren();
  if (p.type !== undefined) metric(details,'Type',(deviceTypes[p.type] || deviceTypes[0]).label);
  if (p.id) metric(details,'Public key',p.id).classList.add('mono');
  if (Number.isFinite(p.lat) && Number.isFinite(p.lon)) {
    const coords = metric(details,'Location',p.lat.toFixed(6)+', '+p.lon.toFixed(6));
    if (mapPrefs.enabled !== false) {
      const link = cardButton('Open in map',()=>{
        closeContactCard();
        if (tab !== 'map' || !mapView?.focus(p)) action(()=>selectTab('map',p));
      });
      link.className = 'cardLink'; coords.append(link);
    }
  }
  for (const [label,stamp] of [['Last advert',p.seen],['Last updated',p.updated],['Last room message',p.roomMessage]]) {
    if (stamp > 0) metric(details,label,new Date(stamp*1000).toLocaleString());
  }
  const fetching = p.id && pendingTelemetry.has(telemetryKey(p.id));
  if (entry.stored) {
    const route = p.hops === undefined ? 'Flood (no saved path)' :
      p.hops === 0 ? 'Direct' : p.hops+' hop'+(p.hops===1?'':'s')+' · '+p.path;
    metric(details,'Outbound path',route);
    const grants = [[2,'Base telemetry'],[4,'Location telemetry'],[8,'Environment telemetry'],[16,'Remote CLI']]
      .filter(([bit])=>p.flags & bit).map(([,label])=>label);
    if (grants.length) metric(details,'Contact permissions',grants.join(', '));
  }
  if (entry.telemetry) {
    renderSensors(details,entry.telemetry.sensors);
    const {packet,undecoded} = entry.telemetry;
    if (undecoded) metric(details,'Undecoded LPP bytes',undecoded.toLowerCase()).classList.add('mono');
    else if (!entry.telemetry.sensors.length) metric(details,'Telemetry note','The reply contains no sensor readings.');
    if (packet) metric(details,'Last telemetry bytes',packet.toLowerCase()).classList.add('mono');
    metric(details,'Last telemetry fetch',new Date(entry.telemetry.at).toLocaleString());
  }
  if (entry.stored) {
    actions.append(cardButton(entry.telemetry ? 'Refresh Telemetry' : 'Get Telemetry',()=>refreshTelemetry(entry),entry.busy || fetching));
    const favourite = cardButton(p.favourite ? 'Unfavourite' : 'Favourite',()=>changeContact(entry,false),entry.busy);
    favourite.id = 'cardFavourite'; actions.append(favourite);
  }
  if (entry.stored && canOpenChat(p)) actions.append(cardButton('Open in chat',()=>{
    closeContactCard();
    if (tab === 'chat') openChat(p); else action(()=>selectTab('chat',p));
  }));
  if (entry.stored) actions.append(cardButton('Delete contact',()=>changeContact(entry,true),entry.busy));
  el('cardStatus').textContent = fetching ? 'Waiting for telemetry…' : entry.note;
}
async function changeContact(entry, remove) {
  if (currentCard !== entry || !entry.stored || entry.busy) return;
  const p = entry.person;
  if (remove && !window.confirm('Are you sure you want to delete '+(p.name || p.id)+' from this node?')) return;
  entry.busy = true;
  const epoch = sessionEpoch;
  renderContactCard(entry);
  try {
    const change = remove ? {action:'delete'} : {action:'favourite',favourite:!p.favourite};
    const data = await api('/contact',{id:p.id,...change});
    if (currentCard === entry) {
      if (remove) closeContactCard();
      else { entry.person = data.contact; entry.busy = false; renderContactCard(entry); el('cardFavourite').focus(); }
    } else if (currentCard?.person.id === p.id) {
      openContactCard(currentCard.person);
    }
    contactPages.clear();
    if (tab === 'contacts') { offset = 0; await readContacts(); }
    if (tab === 'map' && !mapView?.update(p.id,data.contact,data.total)) await selectTab('map');
  } catch (error) {
    if (currentCard === entry) {
      entry.busy = false; entry.note = error.message; renderContactCard(entry);
    } else if (epoch === sessionEpoch) el('notice').textContent = error.message;
  }
}
function bindContactCard() {
  const dialog = el('contactCard');
  el('cardClose').onclick = closeContactCard;
  dialog.oncancel = event=>{event.preventDefault(); closeContactCard();};
  const outside = e=>{
    const box = dialog.getBoundingClientRect();
    return e.target === dialog && (e.clientX < box.left || e.clientX >= box.right || e.clientY < box.top || e.clientY >= box.bottom);
  };
  let fromBackdrop = false;
  dialog.onpointerdown = e=>{fromBackdrop = outside(e);};
  dialog.onclick = e=>{if (fromBackdrop && outside(e)) closeContactCard();};
}
