import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { readFile, mkdir, mkdtemp } from 'node:fs/promises';
import { createHash, X509Certificate } from 'node:crypto';
import { resolve, join } from 'node:path';
import { setTimeout as sleep } from 'node:timers/promises';

// Disposable browser profile. Trust only the isolated fixture public key.
// No certificate-store changes, global certificate bypass or external sites.
const [browser, port, directory] = process.argv.slice(2);
assert(browser && /^\d+$/.test(port) && directory);
const work = resolve('build/phase73-web-fixture');
const certificate = new X509Certificate(await readFile('build/phase73-tls/fixtures/server-cert.der'));
assert(certificate.checkHost('yuanxiangos-test.invalid'));
assert(Date.now() >= Date.parse(certificate.validFrom) && Date.now() <= Date.parse(certificate.validTo));
const pin = createHash('sha256').update(certificate.publicKey.export({type:'spki',format:'der'})).digest('base64');
const password = (await readFile(join(work,'fixture-password.txt'),'ascii')).trim();
assert(/^[0-9a-f]{48}$/.test(password));
await mkdir(directory,{recursive:true});
const profile = await mkdtemp(join(resolve(directory),'browser-profile-'));
const origin = `https://yuanxiangos-test.invalid:${port}`;
const child = spawn(browser,[
 '--headless=new','--no-first-run','--no-default-browser-check',
 '--disable-background-networking','--disable-component-update','--disable-sync',
 '--disable-extensions','--disable-quic','--no-proxy-server',
 '--host-resolver-rules=MAP yuanxiangos-test.invalid 127.0.0.1, MAP * ~NOTFOUND',
 `--ignore-certificate-errors-spki-list=${pin}`,
 `--user-data-dir=${profile}`,'--remote-debugging-address=127.0.0.1',
 '--remote-debugging-port=0','about:blank'
],{stdio:'ignore',windowsHide:true});
let ws;
let sequence=0;
const pending=new Map();
const runtimeErrors=[];
const securityErrors=[];
const networkRequests=new Map();

async function until(check, timeout=90000){
 const deadline=Date.now()+timeout;
 while(Date.now()<deadline){
  const value=await check();if(value)return value;
  await sleep(200);
 }
 throw Error('Timed out waiting for browser condition');
}
function cdp(method,params={}){
 return new Promise((resolve,reject)=>{
  const id=++sequence;
  const timer=setTimeout(()=>{pending.delete(id);reject(Error('CDP timeout: '+method));},15000);
  pending.set(id,{resolve,reject,timer});
  ws.send(JSON.stringify({id,method,params}));
 });
}
async function evaluate(expression){
 const response=await cdp('Runtime.evaluate',{expression,returnByValue:true,awaitPromise:true});
 if(response.exceptionDetails)throw Error('Browser evaluation failed');
 return response.result.value;
}
async function wait(expression,timeout){return until(()=>evaluate(expression),timeout);}

try{
 const debugPort=await until(async()=>{
  try{return (await readFile(join(profile,'DevToolsActivePort'),'utf8')).split(/\r?\n/)[0];}
  catch{return false;}
 },15000);
 const targets=await (await fetch(`http://127.0.0.1:${debugPort}/json/list`)).json();
 const page=targets.find(target=>target.type==='page');
 assert(page && page.webSocketDebuggerUrl);
 ws=new WebSocket(page.webSocketDebuggerUrl);
 await new Promise((resolve,reject)=>{ws.addEventListener('open',resolve,{once:true});ws.addEventListener('error',reject,{once:true});});
 ws.addEventListener('message',event=>{
  const message=JSON.parse(event.data);
  if(message.id&&pending.has(message.id)){
   const task=pending.get(message.id);pending.delete(message.id);clearTimeout(task.timer);
   if(message.error)task.reject(Error(message.error.message));else task.resolve(message.result);
  }
  if(message.method==='Network.requestWillBeSent'){
   const p=message.params;
   const url=new URL(p.request.url);
   if(url.origin===origin){
    const path=url.pathname;
    networkRequests.set(p.requestId,path);
    console.log('[BROWSER HTTP]',p.request.method,path);
   }
  }
  if(message.method==='Network.responseReceived'){
   const p=message.params;
   const path=networkRequests.get(p.requestId);
   if(path)console.log('[BROWSER RESPONSE]',path,p.response.status,p.response.protocol);
  }
  if(message.method==='Network.loadingFailed'){
   const p=message.params;
   const path=networkRequests.get(p.requestId);
   if(path)console.log('[BROWSER NETWORK FAILED]',path,p.errorText);
  }
  if(message.method==='Runtime.exceptionThrown')runtimeErrors.push(true);
  if(message.method==='Log.entryAdded'&&message.params.entry.source==='security'&&message.params.entry.level==='error')securityErrors.push(true);
 });
 await cdp('Runtime.enable');await cdp('Page.enable');await cdp('Log.enable');
 await cdp('Network.enable');
 const navigation=await cdp('Page.navigate',{url:origin+'/'});
 assert(!navigation.errorText,'Browser navigation failed');
 await wait("location.origin==="+JSON.stringify(origin)+" && document.title==='YuanxiangOS Server Manager'",30000);
 assert(await evaluate("document.getElementById('panel').hidden"));
 console.log('[PASS] Real Chromium management page loaded');
 await evaluate("document.getElementById('password').value='';document.getElementById('password').value="+JSON.stringify(password)+";document.getElementById('login').requestSubmit();true");
 try{
  await wait("document.getElementById('message').textContent==='Status updated' && !document.getElementById('panel').hidden",90000);
 }catch(error){
  const state=await evaluate("({message:document.getElementById('message').textContent,panelHidden:document.getElementById('panel').hidden,loginHidden:document.getElementById('login').hidden,passwordCleared:document.getElementById('password').value==='',buttonsDisabled:Array.from(document.querySelectorAll('button')).some(b=>b.disabled)})");
  const safeMessages=['Authentication rejected or expired','Failed to fetch','Verifying credentials...','Status updated','Sign in to inspect server status.','Invalid session response','Too many attempts. Please wait.'];
  if(!safeMessages.includes(state.message)&&!/^Request rejected \\([0-9]{3}\\)$/.test(state.message))state.message='Other browser error';
  console.log('[BROWSER STATE]',JSON.stringify(state));
  console.log('[BROWSER ERRORS]',runtimeErrors.length,securityErrors.length);
  throw error;
 }
 const snapshot=JSON.parse(await evaluate("document.getElementById('snapshot').textContent"));
 assert(snapshot.memory.page_bytes===4096&&snapshot.process_count>=1&&snapshot.network.link_up===true);
 assert(await evaluate("document.getElementById('password').value===''"));
 assert(await evaluate("localStorage.length===0 && sessionStorage.length===0 && document.cookie===''"));
 console.log('[PASS] Browser login, authorized snapshot, password clearing and memory-only session');
 await evaluate("document.getElementById('refresh').click();true");
 await wait("!document.getElementById('refresh').disabled && document.getElementById('message').textContent==='Status updated'",30000);
 console.log('[PASS] Browser refresh completed');
 await evaluate("document.getElementById('logout').click();true");
 await wait("document.getElementById('panel').hidden && !document.getElementById('login').hidden && document.getElementById('message').textContent==='Logged out'",30000);
 assert(await evaluate("document.getElementById('snapshot').textContent===''"));
 assert.equal(runtimeErrors.length,0,'Uncaught browser JavaScript error');
 assert.equal(securityErrors.length,0,'Browser security-policy error');
 console.log('[PASS] Browser logout and DOM cleanup');
 console.log('WebManagement browser acceptance: PASS');
}finally{
 if(ws&&ws.readyState===WebSocket.OPEN){try{await cdp('Browser.close');}catch{}}
 if(ws)ws.close();
 if(child.exitCode===null)child.kill();
}
