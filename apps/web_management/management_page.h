#ifndef YUANXIANGOS_WEB_MANAGEMENT_PAGE_H
#define YUANXIANGOS_WEB_MANAGEMENT_PAGE_H
#include <yuanxiangos/system_brand.h>

namespace YuanxiangOS::Web {

// Static same-origin management UI. No external assets, cookies, persistent
// credentials, dynamic HTML insertion or administrative control operations.
inline constexpr char ManagementScript[] = R"JS((()=>{
'use strict';
const $=id=>document.getElementById(id);
let token='', busy=false;
const message=text=>{$('message').textContent=text;};
function reset(){token='';$('snapshot').textContent='';$('password').value='';$('panel').hidden=true;$('login').hidden=false;}
async function call(path,method='GET',body){
 const headers={};
 if(token)headers.Authorization='Bearer '+token;
 if(body!==undefined)headers['Content-Type']='application/octet-stream';
 const response=await fetch(path,{method,headers,body,credentials:'omit',cache:'no-store',redirect:'error',mode:'same-origin'});
 if(response.status===401){reset();throw Error('Authentication rejected or expired');}
 if(response.status===429)throw Error('Too many attempts. Please wait.');
 if(!response.ok)throw Error('Request rejected ('+response.status+')');
 return response.json();
}
async function execute(operation){
 if(busy)return;
 busy=true;for(const b of document.querySelectorAll('button'))b.disabled=true;
 try{await operation();}catch(error){message(error.message);}finally{busy=false;for(const b of document.querySelectorAll('button'))b.disabled=false;}
}
async function refresh(){const data=await call('/api/status');$('snapshot').textContent=JSON.stringify(data,null,2);message('Status updated');}
$('login').addEventListener('submit',event=>{
 event.preventDefault();execute(async()=>{
 const bytes=new TextEncoder().encode($('password').value);$('password').value='';
 try{
 if(!bytes.length||bytes.length>128)throw Error('Password must contain 1-128 UTF-8 bytes');
 message('Verifying credentials...');
 const data=await call('/api/login','POST',bytes);
 if(typeof data.token!=='string'||! /^[0-9a-f]{64}$/.test(data.token))throw Error('Invalid session response');
 token=data.token;
 try{const confirmed=await call('/api/confirm','POST');if(confirmed.result!=='confirmed')throw Error('Session confirmation failed');}
 catch(error){reset();throw error;}
 $('login').hidden=true;$('panel').hidden=false;await refresh();
 }finally{bytes.fill(0);}
 });
});
$('refresh').addEventListener('click',()=>execute(refresh));
$('logout').addEventListener('click',()=>execute(async()=>{try{await call('/api/logout','POST');message('Logged out');}finally{reset();}}));
window.addEventListener('pagehide',reset);
})();)JS";

inline constexpr char ManagementPageStart[] = R"HTML(<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>)HTML" YUANXIANGOS_PRODUCT_NAME R"HTML( Server Manager</title></head><body><main><h1>)HTML" YUANXIANGOS_PRODUCT_NAME R"HTML( Server Manager</h1><p>Read-only system management</p><form id="login" method="post" action="/api/login"><label for="password">Password</label><input id="password" type="password" required maxlength="128" autocomplete="current-password"><button type="submit">Sign in</button></form><p id="message" role="status">Sign in to inspect server status.</p><section id="panel" hidden><button id="refresh" type="button">Refresh status</button> <button id="logout" type="button">Sign out</button><h2>System status</h2><pre id="snapshot"></pre></section><noscript>JavaScript is required for authenticated management.</noscript></main><script>)HTML";
inline constexpr char ManagementPageEnd[] = "</script></body></html>";
inline constexpr char ManagementPageCsp[] =
    "default-src 'none'; script-src 'sha256-3571luLb52FYOgRFL4Va/VW1heIryoNM/7tivaberBc='; "
    "connect-src 'self'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'";

// Reserve sufficient space for bounded HTTP framing and the hashed CSP.
static_assert(sizeof(ManagementPageStart) + sizeof(ManagementScript) + sizeof(ManagementPageEnd) <= 4096);

}
#endif
