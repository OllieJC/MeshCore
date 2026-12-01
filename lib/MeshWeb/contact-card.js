'use strict';
let currentCard = null;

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
  const entry = {person,stored:false,busy:false,note:'Loading contact…'};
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
  if (entry.stored) {
    const route = p.hops === undefined ? 'Flood (no saved path)' :
      p.hops === 0 ? 'Direct' : p.hops+' hop'+(p.hops===1?'':'s')+' · '+p.path;
    metric(details,'Outbound path',route);
    const grants = [[2,'Base telemetry'],[4,'Location telemetry'],[8,'Environment telemetry'],[16,'Remote CLI']]
      .filter(([bit])=>p.flags & bit).map(([,label])=>label);
    if (grants.length) metric(details,'Contact permissions',grants.join(', '));
    const favourite = cardButton(p.favourite ? 'Unfavourite' : 'Favourite',()=>changeContact(entry,false),entry.busy);
    actions.append(favourite);
  }
  if (entry.stored && canOpenChat(p)) actions.append(cardButton('Open in chat',()=>{
    closeContactCard();
    if (tab === 'chat') openChat(p); else action(()=>selectTab('chat',p));
  }));
  if (entry.stored) actions.append(cardButton('Delete contact',()=>changeContact(entry,true),entry.busy));
  el('cardStatus').textContent = entry.note;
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
      else { entry.person = data.contact; entry.busy = false; renderContactCard(entry); el('cardActions').firstChild.focus(); }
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
