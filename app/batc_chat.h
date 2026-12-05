#pragma once
inline constexpr const char* batcChatScript = R"BATCCHAT((()=>{try{
const style=document.createElement('style');style.textContent='.chat-btn{display:inline-flex;align-items:center;gap:7px;padding:7px 13px;font-size:13px;color:#e5edf8;background:transparent;border:1px solid #4a504e;border-radius:7px;cursor:pointer}.chat-btn:hover{border-color:#83d6b2;color:#83d6b2}.chat-badge{background:#c4584d;color:#fff;border-radius:9px;font-size:11px;font-weight:600;padding:0 6px;line-height:17px}\n#chat-panel{display:none;position:fixed;top:64px;right:28px;width:min(880px,calc(100vw - 32px));height:min(70vh,640px);min-width:300px;min-height:280px;z-index:1030;flex-direction:column;background:#0f1927;border:1px solid #27374c;border-radius:12px;box-shadow:0 18px 50px #000c;resize:both;overflow:hidden}#chat-panel.open{display:flex}\n#chat-head{display:flex;align-items:center;gap:10px;padding:11px 14px;background:#111c2c;border-top:3px solid #83d6b2;border-bottom:1px solid #27374c;cursor:move;user-select:none;touch-action:none}#chat-head strong{font-size:19px;font-weight:600;white-space:nowrap}\n#chat-status{flex:1;min-width:0;font-size:15px;color:#a9bbd3;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}\n#chat-who{background:none;border:0;padding:0;color:#83d6b2;font-size:15px;cursor:pointer}#chat-close{display:grid;place-items:center;width:28px;height:28px;padding:0;border:0;border-radius:6px;background:transparent;color:#a9bbd3;cursor:pointer}#chat-close:hover{background:#ffffff0b;color:#e5edf8}\n#chat-who-list{display:none;flex-wrap:wrap;gap:2px 14px;max-height:110px;overflow-y:auto;padding:7px 14px;border-bottom:1px solid #27374c;font-size:15px;color:#c9d0cc}#chat-who-list.open{display:flex}\n#chat-id{display:flex;flex-wrap:wrap;align-items:center;gap:6px;padding:8px 14px;border-bottom:1px solid #27374c}#chat-as{flex:1 0 100%;font-size:14px;color:#a9bbd3}\n#chat-panel input{flex:1 1 110px;min-width:0;padding:6px 10px;font-size:13px;color:#e5edf8;background:#0a121d;border:1px solid #27374c;border-radius:7px}#chat-panel input:focus{outline:1px solid #83d6b2;border-color:#83d6b2}#chat-panel input:disabled{opacity:.55}\n#chat-messages{flex:1;overflow-y:auto;padding:10px 14px;font-size:17px;line-height:1.4}.cmsg{margin-bottom:6px;overflow-wrap:anywhere}.cmsg-time{color:#7c8584;font-size:14px;margin-right:6px}.cmsg-name{color:#83d6b2;font-weight:500;margin-right:6px}.cmsg.mine .cmsg-name{color:#9becc4}\n#chat-form{display:flex;gap:6px;padding:9px;border-top:1px solid #27374c}#chat-send{padding:6px 14px;font-size:16px;color:#171914;background:#83d6b2;border:0;border-radius:7px;font-weight:600;cursor:pointer}#chat-send:disabled{opacity:.45;cursor:default}\n#chat-note{padding:0 14px 6px;font-size:12px;color:#e08a7f}#chat-note:empty{display:none}\n#chat-id label{flex:1 1 110px;min-width:0;margin:0;font-size:14px;color:#a9bbd3}#chat-id label input{display:block;width:100%;margin-top:3px}\n.cmsg-name,#chat-who-list span{cursor:pointer}.cmsg-name:hover,#chat-who-list span:hover{text-decoration:underline}\n#chat-search-row{display:flex;align-items:center;gap:8px;padding:7px 14px;border-bottom:1px solid #27374c}#chat-search-count{color:#a9bbd3;font-size:14px;white-space:nowrap}\n#chat-filter{display:flex;align-items:center;justify-content:space-between;gap:10px;padding:7px 14px;background:#16304a;border-bottom:1px solid #27374c;font-size:15px;color:#e5edf8}#chat-filter[hidden]{display:none}\n#chat-all{flex-shrink:0;padding:3px 11px;font-size:14px;color:#e5edf8;background:transparent;border:1px solid #4a6482;border-radius:6px;cursor:pointer}#chat-all:hover{border-color:#83d6b2;color:#83d6b2}\n.chat-btn{flex-shrink:0}.chat-badge[hidden]{display:none}#chat-panel input{font:inherit;font-size:16px}#chat-panel{min-width:min(300px,calc(100vw - 16px));max-width:calc(100vw - 16px);max-height:calc(100vh - 16px)}\n';document.head.append(style);
const anchor=document.querySelector('#rec-toggle');if(!anchor)return;
anchor.insertAdjacentHTML('beforebegin','<button id="chat-open" class="chat-btn" type="button" aria-expanded="false" aria-controls="chat-panel" title="BATC wideband chat"><svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M21 15a2 2 0 0 1-2 2H7l-4 4V5a2 2 0 0 1 2-2h14a2 2 0 0 1 2 2z"/></svg><span>Chat</span><span id="chat-badge" class="chat-badge" hidden></span></button>');document.body.insertAdjacentHTML('beforeend','<aside id="chat-panel" aria-label="BATC wideband chat"><div id="chat-head"><strong>BATC wideband chat</strong><span id="chat-status">connecting…</span><button type="button" id="chat-who" hidden title="Who is in the chat">0 in chat ▾</button><button type="button" id="chat-close" aria-label="Close the chat"><svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" aria-hidden="true"><path d="M6 6l12 12M18 6L6 18"/></svg></button></div><div id="chat-who-list"></div><div id="chat-id"><label>Your callsign (or SWL)<input id="chat-call" autocomplete="off" spellcheck="false"></label><label>Your first name<input id="chat-name" autocomplete="off"></label><span id="chat-as"></span></div><div id="chat-search-row"><input id="chat-search" type="search" placeholder="Search callsigns, names or messages" aria-label="Search callsigns, names or messages" autocomplete="off"><span id="chat-search-count" aria-live="polite"></span></div><div id="chat-filter" hidden><span id="chat-filter-text"></span><button type="button" id="chat-all">Show all</button></div><div id="chat-messages" aria-live="polite"></div><div id="chat-note"></div><form id="chat-form"><input id="chat-input" maxlength="500" autocomplete="off" aria-label="Message"><button type="submit" id="chat-send">Send</button></form></aside>');

    const panel=document.querySelector('#chat-panel'),btn=document.querySelector('#chat-open'),badge=document.querySelector('#chat-badge'),list=document.querySelector('#chat-messages'),status=document.querySelector('#chat-status'),who=document.querySelector('#chat-who'),whoList=document.querySelector('#chat-who-list'),callBox=document.querySelector('#chat-call'),nameBox=document.querySelector('#chat-name'),asLine=document.querySelector('#chat-as'),input=document.querySelector('#chat-input'),send=document.querySelector('#chat-send'),note=document.querySelector('#chat-note'),head=document.querySelector('#chat-head');
    const keep=(k,v)=>{try{if(v===undefined)return localStorage.getItem(k)||'';localStorage.setItem(k,v);}catch(e){}return '';};
    let started=false,last=0,generation=-1,unread=0,busy=false,online=false,tick=0;

    let socket=null,reconnect=null,quitting=false,lastData=0,nickSent='',sequence=0;
    const chat={connected:false,viewers:null,error:'',generation:0,nicks:[],messages:[]};
    const add=m=>{if(!m||typeof m!=='object')return;const item={n:++sequence,time:typeof m.time==='string'?m.time:'',name:typeof m.name==='string'?m.name:'',message:typeof m.message==='string'?m.message:''};if(item.name||item.message)chat.messages.push(item);if(chat.messages.length>300)chat.messages.shift();};
    function connectChat(){
      if(quitting||socket)return;chat.error='';
      const ws=new WebSocket('wss://eshail.batc.org.uk/wb/chat/socket.io/?EIO=4&transport=websocket&room=eshail-wb');socket=ws;lastData=Date.now();nickSent='';
      ws.onmessage=e=>{if(ws!==socket||typeof e.data!=='string')return;lastData=Date.now();const packet=e.data;
        if(packet.length>4*1024*1024){ws.close();return;}
        if(packet==='2'){ws.send('3');return;}
        if(packet[0]==='0'){ws.send('40');return;}
        if(packet.startsWith('40')){chat.connected=true;chat.error='';pollChat();return;}
        if(!packet.startsWith('42'))return;
        try{const [event,data]=JSON.parse(packet.slice(2));if(!data||typeof data!=='object')return;
          if(event==='history'){chat.messages=[];if(Array.isArray(data.history))data.history.forEach(add);chat.generation++;}
          else if(event==='message')add(data);
          if((event==='history'||event==='nicks')&&Array.isArray(data.nicks))chat.nicks=data.nicks.filter(x=>typeof x==='string');
          if(event==='viewers')chat.viewers=Number.isFinite(data.num)?data.num:null;
          pollChat();
        }catch{}
      };
      ws.onerror=()=>{chat.error='BATC chat not reachable';};
      ws.onclose=()=>{if(socket!==ws)return;socket=null;chat.connected=false;chat.nicks=[];chat.error='Reconnecting...';pollChat();if(!quitting)reconnect=setTimeout(connectChat,5000);};
    }
    const watchdog=setInterval(()=>{if(socket&&Date.now()-lastData>40000)socket.close();},2000);
    window.addEventListener('pagehide',()=>{quitting=true;clearInterval(watchdog);clearTimeout(reconnect);if(socket)socket.close();});

    const isOpen=()=>panel.classList.contains('open'),me=()=>(callBox.value.trim()+' '+nameBox.value.trim()).trim();
    callBox.value=keep('chatCall');nameBox.value=keep('chatName');
    function identity(){keep('chatCall',callBox.value);keep('chatName',nameBox.value);
      asLine.textContent=callBox.value?'You appear as: '+me():'Enter your callsign to write in the chat.';input.disabled=send.disabled=!online||!callBox.value;
      input.placeholder=!callBox.value?'Enter your callsign first':online?'Message':'Not connected';}
    callBox.oninput=nameBox.oninput=identity;
    function clock(iso){const d=new Date(iso);return isNaN(d)?'':d.toLocaleTimeString([],{hour:'2-digit',minute:'2-digit'});}
    let only='';
    const filterBar=document.querySelector('#chat-filter'),filterText=document.querySelector('#chat-filter-text'),search=document.querySelector('#chat-search'),searchCount=document.querySelector('#chat-search-count');
    const wanted=(name,message)=>{const q=search.value.trim().toLocaleLowerCase();return (!only||name===only||(me()!==''&&name===me()))&&(!q||name.toLocaleLowerCase().includes(q)||message.toLocaleLowerCase().includes(q));};
    function filtered(){filterBar.hidden=!only;if(only){const n=[...list.children].filter(r=>r.dataset.name===only).length;filterText.textContent='Showing only '+only+' ('+n+(n===1?' message)':' messages)');}const n=[...list.children].filter(r=>!r.hidden).length;searchCount.textContent=search.value.trim()?n+(n===1?' match':' matches'):'';}
    function applyFilters(){for(const row of list.children)row.hidden=!wanted(row.dataset.name,row.dataset.message);filtered();list.scrollTop=list.scrollHeight;}
    function pick(name){only=name.trim();applyFilters();}
    search.oninput=applyFilters;
    document.querySelector('#chat-all').onclick=()=>pick('');
    function line(m){const row=document.createElement('div'),t=document.createElement('span'),n=document.createElement('span'),x=document.createElement('span');row.className='cmsg'+(me()&&m.name===me()?' mine':'');
      t.className='cmsg-time';t.textContent=clock(m.time);n.className='cmsg-name';n.textContent=m.name;x.textContent=m.message;row.dataset.name=m.name.trim();row.dataset.message=m.message;row.hidden=!wanted(row.dataset.name,row.dataset.message);n.title='Show only messages from '+m.name;n.onclick=()=>pick(m.name);row.append(t,n,x);list.append(row);while(list.children.length>300)list.firstElementChild.remove();}
    function names(nicks){const seen=[...new Set(nicks.map(s=>s.trim()).filter(Boolean))].sort((a,b)=>a.localeCompare(b));who.hidden=!online;who.textContent=seen.length+' in chat '+(whoList.classList.contains('open')?'▴':'▾');
      whoList.replaceChildren(...seen.map(s=>{const e=document.createElement('span');e.textContent=s;e.title='Show only messages from '+s;e.onclick=()=>{whoList.classList.remove('open');pick(s);pollChat();};if(s===me())e.style.color='#89c7a4';return e;}));}
    async function pollChat(){if(busy)return;busy=true;
      try{const d={...chat,reset:generation!==chat.generation,messages:chat.messages.filter(m=>generation!==chat.generation||m.n>last)};
        const atEnd=d.reset||list.scrollHeight-list.scrollTop-list.clientHeight<40;if(d.reset){list.replaceChildren();last=0;}
        for(const m of d.messages){line(m);last=m.n;if(!d.reset&&!isOpen())unread++;}filtered();generation=d.generation;online=d.connected;
        status.textContent=d.connected?(d.viewers==null?'connected':d.viewers+' watching'):(d.error||'connecting…');names(d.nicks);
        if(atEnd)list.scrollTop=list.scrollHeight;badge.hidden=!unread;badge.textContent=unread>99?'99+':unread;}
      catch(e){online=false;status.textContent='Chat unavailable';}
      busy=false;identity();}
    function show(on){panel.classList.toggle('open',on);btn.setAttribute('aria-expanded',String(on));if(!on)return;started=true;connectChat();unread=0;badge.hidden=true;pollChat();const box=panel.getBoundingClientRect();place(box.left,box.top);list.scrollTop=list.scrollHeight;(callBox.value?input:callBox).focus();}
    btn.onclick=()=>show(!isOpen());document.querySelector('#chat-close').onclick=()=>show(false);
    who.onclick=()=>{whoList.classList.toggle('open');pollChat();};
    document.querySelector('#chat-form').onsubmit=async e=>{e.preventDefault();const text=input.value.trim();if(!text||!callBox.value)return;
      try{if(!online||!socket||socket.readyState!==WebSocket.OPEN)throw Error('Not connected to BATC chat');const nick=me();if(nick!==nickSent){socket.send('42'+JSON.stringify(['setnick',{nick}]));nickSent=nick;}socket.send('42'+JSON.stringify(['message',{message:text.slice(0,500)}]));input.value='';note.textContent='';setTimeout(pollChat,500);}catch(err){note.textContent=err.message;}};
    setInterval(()=>{tick++;if(started&&!document.hidden&&(isOpen()||tick%3===0))pollChat();},2000);
    // movable by its title bar (position remembered in this browser)
    function place(left,top){panel.style.right='auto';panel.style.left=Math.max(0,Math.min(innerWidth-panel.offsetWidth,left))+'px';panel.style.top=Math.max(0,Math.min(innerHeight-panel.offsetHeight,top))+'px';}
    try{const p=JSON.parse(keep('chatPos')||'null');if(p&&isFinite(p.l)&&isFinite(p.t))place(p.l,p.t);}catch(e){}
    window.addEventListener('resize',()=>{if(!isOpen())return;const b=panel.getBoundingClientRect();place(b.left,b.top);});
    head.addEventListener('pointerdown',e=>{if(e.target.closest('button'))return;const box=panel.getBoundingClientRect(),dx=e.clientX-box.left,dy=e.clientY-box.top;head.setPointerCapture(e.pointerId);
      const move=ev=>place(ev.clientX-dx,ev.clientY-dy),stop=()=>{head.removeEventListener('pointermove',move);head.removeEventListener('pointerup',stop);keep('chatPos',JSON.stringify({l:parseInt(panel.style.left),t:parseInt(panel.style.top)}));};
      head.addEventListener('pointermove',move);head.addEventListener('pointerup',stop);});
    identity();
  }catch(error){console.error('Chat panel unavailable',error);}})();)BATCCHAT";
