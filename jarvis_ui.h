/*
 * JARVIS v5.0 — Web UI
 * يحتوي على HTML+CSS+JavaScript للواجهة الرئيسية
 * منفصل عن Jarvis.ino لتجنب مشاكل Arduino preprocessor مع JavaScript keywords
 */
#pragma once

// ─── الصفحة الرئيسية (SSE + Tabs) ────────────────────────────
static const char PAGE_MAIN_JS[] PROGMEM = R"RAWJS(
<script>
(function(){
var TABS=[
  {id:'chat',   icon:'💬', label:'Chat'},
  {id:'victims',icon:'📡', label:'BLE'},
  {id:'wifi',   icon:'📶', label:'WiFi'},
  {id:'ctrl',   icon:'🎮', label:'Control'},
  {id:'info',   icon:'i',            label:'Info'}
];
var curTab='chat', seq=-1, busy=false, state={}, chatLog=[], evtSrc=null;

var tb=document.getElementById('tabbar');
tb.style.display='';

var buildTabs=function(){
  tb.innerHTML=TABS.map(function(t){
    return '<button class="tab'+(t.id===curTab?' active':'')+'" onclick="JARVIS.switchTab(\''+t.id+'\')">'+t.icon+' '+t.label+'</button>';
  }).join('');
};

var sigColor=function(r){var p=Math.max(0,Math.min(100,(r+100)*2));return p>60?'#00cc44':p>30?'#ffdd00':'#ff3030';};
var sigBar=function(r,w){w=w||50;var p=Math.max(0,Math.min(100,(r+100)*2));return '<div class="bar" style="width:'+Math.round(p*w/100)+'px;background:'+sigColor(r)+'"></div>';};
var typeIcon=function(t){return t==1?'🍎':t==2?'🤖':t==3?'🫟':'📱';};
var esc=function(s){var d=document.createElement('div');d.textContent=s;return d.innerHTML;};

var addMsg=function(cls,txt){
  chatLog.push({c:cls,t:txt});
  if(chatLog.length>60) chatLog.shift();
  if(curTab==='chat'){
    var l=document.getElementById('log');
    if(l){var d=document.createElement('div');d.className='m '+cls;d.textContent=txt;l.appendChild(d);l.scrollTop=1e9;}
  }
};

var renderChat=function(){
  return '<div class="chaos-banner" id="cb" style="'+(state.chaos?'':'display:none')+'">🔴 CHAOS MODE — BLE SPAM نشط!</div>'
    +'<div class="card"><div id="log">'+chatLog.map(function(m){return '<div class="m '+m.c+'">'+esc(m.t)+'</div>';}).join('')+'</div></div>'
    +'<div class="card">'
    +'<div class="row" style="margin-bottom:6px">'
    +'<input id="q" placeholder="احچي ويه جارفس..." autocomplete="off">'
    +'<button id="sb" onclick="JARVIS.send()">↑</button>'
    +'</div>'
    +'<div class="tip">جرب: وقت | نكتة | حقيقة | chaos | وضعي</div>'
    +'</div>';
};

var renderVictims=function(){
  var v=state.victims||[];
  var rows=v.length?v.slice(0,30).map(function(vi){
    return '<div class="victim">'+sigBar(vi.rssi,60)
      +'<div class="vrow"><span>'+typeIcon(vi.type)+' <span class="vbadge">'+(vi.vendor||'')+'</span>'+esc(vi.name||vi.addr)+'</span>'
      +'<span style="color:var(--d)">'+vi.rssi+'dBm</span></div>'
      +'<div class="vendor">'+esc(vi.addr)+'</div></div>';
  }).join(''):'<div style="color:var(--d);padding:8px">لا ضحايا — فعّل CHAOS MODE</div>';
  return '<div class="card"><div class="section-title">ضحايا البلوتوث <span style="color:var(--r)">'+v.length+'</span></div>'+rows+'</div>';
};

var renderWifi=function(){
  var w=state.wifi||[];
  var rows=w.length?w.map(function(n){
    var p=Math.max(0,Math.min(100,(n.rssi+100)*2));
    return '<div class="wifi-row">'
      +'<div class="wifi-bar" style="background:'+sigColor(n.rssi)+';width:'+Math.round(p*0.4)+'px;height:4px;border-radius:2px"></div>'
      +(n.enc?'🔒':'🔓')+' <b>'+esc(n.ssid||'(hidden)')+'</b>'
      +'<span style="color:var(--d);margin-left:auto">ch'+n.ch+' '+n.rssi+'dBm</span>'
      +'<button class="g" style="padding:2px 7px;font-size:10px;margin-left:4px" onclick="JARVIS.deauth(\''+esc(n.bssid||'')+'\','+n.ch+')">⚡</button>'
      +'</div>';
  }).join(''):'<div style="color:var(--d);padding:8px">اضغط Scan للبحث</div>';
  return '<div class="card">'
    +'<div class="section-title" style="margin-bottom:6px">شبكات WiFi <span style="color:var(--c)">'+w.length+'</span>'
    +'<button class="g" style="float:left;padding:4px 10px;font-size:11px" onclick="JARVIS.wifiScan()">📡 Scan</button></div>'
    +'<div id="wflist">'+rows+'</div></div>';
};

var renderCtrl=function(){
  return '<div class="card">'
    +'<div class="section-title">CHAOS Control</div>'
    +'<div class="row" style="margin-bottom:8px">'
    +'<button class="r" style="flex:1" onclick="JARVIS.chaos(true)">😈 CHAOS ON</button>'
    +'<button class="g" style="flex:1" onclick="JARVIS.chaos(false)">😇 OFF</button>'
    +'</div>'
    +'<div class="row" style="margin-bottom:8px">'
    +'<button class="o" style="flex:1" onclick="JARVIS.wifiScan()">📡 WiFi Scan</button>'
    +'<button class="pu" style="flex:1" onclick="JARVIS.clearMem()">🧠 مسح الذاكرة</button>'
    +'</div>'
    +'<label>BLE SPAM Target:</label>'
    +'<select id="spamType" onchange="JARVIS.setSpam(this.value)">'
    +'<option value="0">🍎 Apple — AirDrop Popup</option>'
    +'<option value="1">🤖 Android — Fast Pair</option>'
    +'<option value="2">🫟 Windows — Swift Pair</option>'
    +'<option value="3" selected>🔥 الكل — دور</option>'
    +'</select></div>'
    +'<div class="card"><div class="section-title">مشاعر العيون</div>'
    +'<div class="moods">'
    +[['happy','😊'],['excited','🤩'],['love','😍'],['surprised','😮'],
      ['smug','😏'],['angry','😠'],['sad','😢'],['sleepy','😴'],
      ['chaos','😈'],['normal','😐']].map(function(p){
        return '<button class="g" onclick="JARVIS.mood(\''+p[0]+'\')">'+p[1]+'</button>';
      }).join('')
    +'</div>'
    +'<div class="row" style="margin-top:8px">'
    +'<input id="saytxt" placeholder="نص على الشاشة...">'
    +'<button class="g" onclick="JARVIS.say()">اعرض</button>'
    +'</div></div>';
};

var renderInfo=function(){
  var s=state;
  var rows=[
    ['المزاج', s.mood||'---'],
    ['الوقت',  s.time||'---'],
    ['Uptime', s.uptime||'---'],
    ['الذاكرة', (s.mem||0)+'/50 رسالة'],
    ['CHAOS MODE', s.chaos?'🔴 نشط':'⚫ متوقف'],
    ['BT Victims', (s.victims?s.victims.length:0)+' جهاز'],
    ['WiFi Nets',  (s.wifi?s.wifi.length:0)+' شبكة'],
    ['CONSOLE', s.console_online?'🟢 متصل':'🔴 offline'],
  ].map(function(r){return '<div class="stat">'+r[0]+'<span>'+r[1]+'</span></div>';}).join('');
  return '<div class="card"><div class="section-title">حالة JARVIS</div>'+rows+'</div>'
    +'<div class="card" style="display:flex;gap:8px;flex-wrap:wrap">'
    +'<a href="/settings" style="flex:1"><button class="g" style="width:100%">⚙️ الإعدادات</button></a>'
    +'<a href="/stats" style="flex:1"><button class="g" style="width:100%">📊 الإحصائيات</button></a>'
    +'<a href="/update" style="flex:1"><button class="pu" style="width:100%">🔄 OTA</button></a>'
    +'</div>';
};

var renderCurrent=function(){
  var m=document.getElementById('main');
  if(!m) return;
  if(curTab==='chat')    m.innerHTML=renderChat();
  else if(curTab==='victims') m.innerHTML=renderVictims();
  else if(curTab==='wifi')    m.innerHTML=renderWifi();
  else if(curTab==='ctrl')    m.innerHTML=renderCtrl();
  else if(curTab==='info')    m.innerHTML=renderInfo();
  afterRender();
};

var afterRender=function(){
  if(curTab==='chat'){
    var q=document.getElementById('q');
    if(q) q.addEventListener('keydown',function(e){if(e.key==='Enter'&&!e.shiftKey){e.preventDefault();JARVIS.send();}});
    var l=document.getElementById('log');
    if(l) l.scrollTop=1e9;
  }
};

var connectSSE=function(){
  if(evtSrc) evtSrc.close();
  evtSrc=new EventSource('/api/sse');
  evtSrc.onopen=function(){
    var d=document.getElementById('ssedot'); if(d) d.className='sse-dot';
    var s=document.getElementById('ssestat'); if(s) s.textContent='متصل';
  };
  evtSrc.onerror=function(){
    var d=document.getElementById('ssedot'); if(d) d.className='sse-dot disconn';
    var s=document.getElementById('ssestat'); if(s) s.textContent='انقطع — يعيد الاتصال...';
    setTimeout(connectSSE,4000);
  };
  evtSrc.addEventListener('state',function(e){
    try{
      var s=JSON.parse(e.data);
      var prevSeq=seq;
      state=s; seq=s.seq||seq;
      if(curTab==='chat'){
        var cb=document.getElementById('cb');
        if(cb) cb.style.display=s.chaos?'':'none';
        if(s.seq!==prevSeq&&!s.busy&&!s.error&&s.reply){
          var w=document.getElementById('ai-typing'); if(w) w.remove();
          addMsg('j',s.reply);
          busy=false;
          var sb=document.getElementById('sb'); if(sb) sb.disabled=false;
          var q=document.getElementById('q'); if(q) q.focus();
        } else if(s.seq!==prevSeq&&s.error&&s.error.length){
          var w2=document.getElementById('ai-typing'); if(w2) w2.remove();
          addMsg('e','خطأ: '+s.error);
          busy=false;
          var sb2=document.getElementById('sb'); if(sb2) sb2.disabled=false;
        }
      } else if(curTab==='victims'||curTab==='wifi'||curTab==='info'){
        renderCurrent();
      }
    }catch(err){}
  });
  evtSrc.addEventListener('victim',function(e){
    try{
      var v=JSON.parse(e.data);
      if(!state.victims) state.victims=[];
      var idx=-1;
      for(var i=0;i<state.victims.length;i++) if(state.victims[i].addr===v.addr){idx=i;break;}
      if(idx>=0){var old=state.victims[idx];for(var k in v) old[k]=v[k];}
      else state.victims.push(v);
      if(curTab==='victims') renderCurrent();
    }catch(e2){}
  });
};

// ── Public API ──
window.JARVIS={
  switchTab: function(id){ curTab=id; buildTabs(); renderCurrent(); },
  send: function(){
    var q=document.getElementById('q');
    var sb=document.getElementById('sb');
    if(!q||!sb) return;
    var t=q.value.trim();
    if(!t||busy) return;
    q.value=''; addMsg('u',t);
    busy=true; sb.disabled=true;
    var xhr=new XMLHttpRequest();
    xhr.open('POST','/api/chat');
    xhr.setRequestHeader('Content-Type','application/x-www-form-urlencoded');
    xhr.onload=function(){
      if(xhr.status!==200){addMsg('e','مشغول — انتظر');busy=false;sb.disabled=false;return;}
      var l=document.getElementById('log');
      if(l){var w=document.createElement('div');w.className='m j';w.id='ai-typing';w.textContent='... يفكر 🤔';l.appendChild(w);l.scrollTop=1e9;}
    };
    xhr.send('msg='+encodeURIComponent(t));
  },
  mood: function(m){ var x=new XMLHttpRequest();x.open('GET','/api/mood?m='+m);x.send(); },
  say:  function(){
    var t=document.getElementById('saytxt');
    if(t&&t.value.trim()){var x=new XMLHttpRequest();x.open('GET','/api/say?t='+encodeURIComponent(t.value));x.send();t.value='';}
  },
  chaos: function(on){var x=new XMLHttpRequest();x.open('GET','/api/chaos?on='+(on?'1':'0'));x.send();},
  wifiScan: function(){
    if(curTab==='wifi'){var wf=document.getElementById('wflist');if(wf)wf.innerHTML='<div style="color:var(--d);padding:8px">🔍 جاري المسح...</div>';}
    var x=new XMLHttpRequest();x.open('GET','/api/wifi_scan');x.send();
  },
  setSpam: function(t){var x=new XMLHttpRequest();x.open('GET','/api/spam_type?t='+t);x.send();},
  clearMem: function(){if(confirm('مسح كل ذاكرة JARVIS؟')){var x=new XMLHttpRequest();x.open('GET','/api/clear_mem');x.send();}},
  deauth: function(bssid,ch){if(!bssid)return;var x=new XMLHttpRequest();x.open('GET','/api/deauth?bssid='+encodeURIComponent(bssid)+'&ch='+ch);x.send();}
};

// ── Init ──
buildTabs();
renderCurrent();
addMsg('j','هلا بيك! JARVIS v5.0 جاهز 😈\nجرب: نكتة | حقيقة | chaos | وضعي');
connectSSE();
})();
</script>
)RAWJS";
