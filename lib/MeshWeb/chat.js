'use strict';
let chatPrefix = '', chatBoot = null, chatIndex = 0, activeThread = '';
let joinedChannels = [], newChat = null;
const chatRows = new Map(), chatLimit = 1000;
const chatClock = new Intl.DateTimeFormat(undefined,{hour:'2-digit',minute:'2-digit'});
const chatDay = new Intl.DateTimeFormat(undefined,{month:'short',day:'numeric'});
const threadPattern = /^(?:c[0-9a-f]{16}|d[0-9a-f]{64})$/i;

function chatCursor() {
  return chatBoot === null ? {since:0} : {since:chatIndex,bootId:chatBoot};
}
function clearChatSession() {
  chatRows.clear(); joinedChannels = []; newChat = null; activeThread = chatPrefix = ''; chatBoot = null; chatIndex = 0;
  el('chat').dataset.view = 'list';
  el('channels').replaceChildren(); el('messages').replaceChildren(); el('compose').hidden = true;
  el('chatTitle').textContent = 'Messages'; el('chatKind').textContent = '';
  el('chatSearch').value = el('message').value = el('chatStorageNotice').textContent = '';
  el('chatList').querySelector('details').open = false;
}
function storageNotice() {
  el('chatStorageNotice').textContent = 'Browser storage is unavailable or full. New messages may only last for this session.';
}
function readChatRow(id, value) {
  try {
    const row = JSON.parse(value);
    if (row && threadPattern.test(row.thread) && typeof row.text === 'string' &&
        typeof row.source === 'string' && Number.isFinite(row.at)) chatRows.set(id,row);
  } catch { /* Ignore an incomplete local record. */ }
}
function openChat(contact) {
  const prefix = 'meshChat.v1.' + state.nodeId + '.';
  if (chatPrefix !== prefix) {
    clearChatSession();
    if (/^[0-9a-f]{64}$/i.test(state.nodeId)) {
      chatPrefix = prefix;
      try {
        for (const key of Object.keys(localStorage)) {
          if (key.startsWith(prefix)) readChatRow(key.slice(prefix.length),localStorage.getItem(key));
        }
        trimChat();
      } catch { storageNotice(); }
    }
  }
  el('chat').dataset.view = 'list';
  if (contact) {
    newChat = {id:'d'+contact.id,name:contact.name};
    el('chatSearch').value = '';
    chooseThread(newChat.id);
  } else drawChat(true);
}
function chronological(a,b) {
  return a.at - b.at || a.seq - b.seq;
}
function trimChat() {
  if (chatRows.size <= chatLimit) return;
  const oldest = [...chatRows].sort((a,b)=>chronological(a[1],b[1])).slice(0,chatRows.size-chatLimit);
  for (const [id] of oldest) {
    chatRows.delete(id);
    try { if (chatPrefix) localStorage.removeItem(chatPrefix+id); } catch { storageNotice(); }
  }
}
function receiveChat(data) {
  let changed = false;
  if (data.channels) { joinedChannels = data.channels; changed = true; }
  if (Array.isArray(data.messages)) {
    const first = data.cursor - data.messages.length + 1;
    data.messages.forEach((message,i)=>{
      const seq = first+i, id = data.bootId+'.'+seq;
      if (chatRows.has(id) || !threadPattern.test(message.thread)) return;
      const row = {...message,seq,at:Date.now()};
      chatRows.set(id,row); changed = true;
      trimChat();
      try { if (chatPrefix) localStorage.setItem(chatPrefix+id,JSON.stringify(row)); } catch { storageNotice(); }
    });
    chatIndex = data.bootId === chatBoot ? Math.max(chatIndex,data.cursor) : data.cursor;
    chatBoot = data.bootId;
  }
  if (changed) drawChat();
}
function chatText(row) {
  if (row.sent) return {author:'You',body:row.text};
  if (row.thread[0] === 'c') {
    const split = row.text.indexOf(': ');
    if (split > 0) return {author:row.text.slice(0,split),body:row.text.slice(split+2)};
  }
  return {author:row.source,body:row.text};
}
function appendMessageText(container, text, inThread) {
  let start = 0;
  for (const match of text.matchAll(/@\[([^\[\]\r\n]+)\]/g)) {
    const name = match[1];
    if (!name.trim()) continue;
    const mention = inThread ? contactName({name}) : document.createElement('span');
    mention.classList.add('mention');
    mention.textContent = '@'+name;
    container.append(text.slice(start,match.index),mention);
    start = match.index + match[0].length;
  }
  container.append(text.slice(start));
}
function chatTime(row, compact) {
  const date = new Date(row.time ? row.time*1000 : row.at);
  const today = date.toDateString() === new Date().toDateString();
  const time = chatClock.format(date), day = chatDay.format(date);
  const tag = element('time',today ? time : compact ? day : day+' · '+time);
  tag.dateTime = date.toISOString(); tag.title = date.toDateString()+' '+time;
  return tag;
}
function chooseThread(id) {
  if (activeThread !== id) el('message').value = '';
  activeThread = id; el('chat').dataset.view = 'thread'; drawChat(true);
  if (el('chatBack').offsetWidth) el('chatBack').focus();
}
function drawChat(scrollToEnd = false, listOnly = false) {
  const threads = new Map(joinedChannels.map(c=>[c.thread,{name:c.name,slot:c.id}]));
  if (newChat) threads.set(newChat.id,{name:newChat.name});
  const history = [...chatRows.values()].sort(chronological);
  for (const row of history) {
    let thread = threads.get(row.thread);
    if (!thread) { thread = {}; threads.set(row.thread,thread); }
    if (thread.slot === undefined) thread.name = row.source;
    thread.last = row;
  }
  const choices = [...threads].sort((a,b)=>(b[1].last?.at || 0)-(a[1].last?.at || 0) ||
    (b[1].last?.seq || 0)-(a[1].last?.seq || 0));
  if (!threads.has(activeThread)) { activeThread = choices[0]?.[0] || ''; scrollToEnd = true; }
  const query = el('chatSearch').value.trim().toLowerCase();
  const list = el('channels'), focused = document.activeElement?.dataset.thread;
  list.replaceChildren();
  for (const [id,thread] of choices) {
    if (!thread.name.toLowerCase().includes(query)) continue;
    const button = document.createElement('button'); button.className = 'threadChoice'; button.type = 'button';
    button.dataset.thread = id; button.setAttribute('aria-current',String(id === activeThread));
    button.append(element('strong',thread.name));
    if (thread.last) {
      const {author,body} = chatText(thread.last);
      const prefix = id[0] === 'd' ? 'Direct · '+(thread.last.sent ? 'You: ' : '') : author+': ';
      const preview = element('small',prefix);
      appendMessageText(preview,body,false);
      button.append(chatTime(thread.last,true),preview);
    } else button.append(element('small',id[0] === 'd' ? 'Direct message' : 'Channel'));
    button.onclick = ()=>chooseThread(id);
    list.append(button);
    if (focused === id) button.focus({preventScroll:true});
  }
  if (!list.childElementCount) list.append(element('small',query ? 'No matching conversations.' : 'No conversations yet.'));
  if (listOnly) return;
  const thread = threads.get(activeThread), direct = activeThread[0] === 'd';
  if (thread && direct) el('chatTitle').replaceChildren(contactName({id:activeThread.slice(1),name:thread.name}));
  else el('chatTitle').textContent = thread?.name || 'Messages';
  el('chatKind').textContent = !thread ? '' : direct ? 'Direct message' : thread.slot === undefined ? 'Channel · no longer joined' : 'Channel';
  el('compose').hidden = !thread || (!direct && thread.slot === undefined);
  const log = el('messages'), oldScroll = log.scrollTop;
  const atEnd = log.scrollHeight - log.clientHeight - oldScroll < 12;
  const bubbles = document.createDocumentFragment();
  for (const row of history) {
    if (row.thread !== activeThread) continue;
    const bubble = document.createElement('div'), {author,body} = chatText(row);
    bubble.className = row.sent ? 'bubble mine' : 'bubble';
    const sender = element('strong',author);
    if (!row.sent && (direct || row.text.indexOf(': ') > 0)) {
      sender.replaceChildren(contactName(direct ? {name:author,id:row.thread.slice(1)} : {name:author}));
    }
    const message = document.createElement('p');
    appendMessageText(message,body,true);
    bubble.append(sender,message,chatTime(row,false));
    bubbles.append(bubble);
  }
  if (!bubbles.childElementCount) bubbles.append(element('small',thread ? 'No messages yet.' : 'Select a conversation.'));
  log.replaceChildren(bubbles);
  log.scrollTop = scrollToEnd || atEnd ? log.scrollHeight : oldScroll;
}
function bindChat() {
  el('chatSearch').oninput = ()=>drawChat(false,true);
  el('chatBack').onclick = ()=>{
    el('chat').dataset.view = 'list';
    (el('channels').querySelector('[aria-current=true]') || el('chatSearch')).focus();
  };
  window.addEventListener('storage',event=>{
    if (!chatPrefix || event.storageArea !== localStorage) return;
    if (event.key === null) { chatRows.clear(); drawChat(); return; }
    if (!event.key.startsWith(chatPrefix)) return;
    const id = event.key.slice(chatPrefix.length);
    if (event.newValue) readChatRow(id,event.newValue); else chatRows.delete(id);
    if (tab === 'chat') drawChat();
  });
  form('compose',async ()=>{
    const thread = activeThread, text = el('message').value;
    if (!thread || !text.trim()) return;
    const channel = joinedChannels.find(c=>c.thread === thread);
    if (!channel && thread[0] !== 'd') return;
    const target = channel ? {channel:channel.id,thread} : {peer:thread.slice(1)};
    const data = await api('/send',{...chatCursor(),...target,text});
    receiveChat(data);
    if (activeThread === thread && el('message').value === text) {
      el('message').value = ''; el('messages').scrollTop = el('messages').scrollHeight;
    }
  });
  form('join',async ()=>{
    const name = el('channelName').value.trim();
    const data = await api('/join',{name,key:el('channelKey').value.trim()});
    receiveChat(data); el('join').reset(); el('chatList').querySelector('details').open = false;
    const channel = data.channels.find(c=>c.name === name);
    if (channel) { el('chatSearch').value = ''; chooseThread(channel.thread); }
  });
}
