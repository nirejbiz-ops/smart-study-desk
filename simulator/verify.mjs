import assert from 'node:assert/strict'
const base=process.env.DESK_BASE_URL||'http://127.0.0.1:8787'
async function api(path,body,headers={}){const r=await fetch(base+path,{method:body?'POST':'GET',headers:{origin:base,'content-type':'application/json',...headers},body:body?JSON.stringify(body):undefined});const data=await r.json();return {status:r.status,data,headers:r.headers}}
const initial=await api('/api/state');assert.equal(initial.status,200)
let s=initial.data.state
async function action(type,extra={}){const id=crypto.randomUUID(),expectedVersion=s.version;const result=await api('/api/action',{id,type,expectedVersion,...extra});assert.equal(result.status,200,JSON.stringify(result.data));s=result.data.state;return {id,expectedVersion,result}}
await action('reset');assert.equal(s.status,'idle')
const start=await action('start');assert.equal(s.phase,'focus');assert.equal(s.status,'running')
const device=await api('/api/device/sync',{deviceId:'desk-1',appliedVersion:s.version},{authorization:'Bearer '+(process.env.DEVICE_TOKEN||'dev-device-token')});assert.equal(device.status,200);assert.equal(device.data.state.version,s.version)
const duplicate=await api('/api/action',{id:start.id,type:'start',expectedVersion:start.expectedVersion});assert.equal(duplicate.status,200);assert.equal(duplicate.data.state.version,s.version)
const stale=await api('/api/action',{id:crypto.randomUUID(),type:'reset',expectedVersion:s.version-1});assert.equal(stale.status,409)
await action('pause');assert.equal(s.status,'paused');assert.equal(s.endAt,null)
await action('resume');assert.equal(s.status,'running');assert.ok(s.endAt>Date.now())
await action('reset');assert.equal(s.status,'idle')
const reloaded=(await api('/api/state')).data.state;assert.equal(reloaded.version,s.version);assert.equal(reloaded.status,'idle')
const unauthorized=await api('/api/device/sync',{deviceId:'desk-1',appliedVersion:0},{authorization:'Bearer wrong'});assert.equal(unauthorized.status,401)
const crossOrigin=await api('/api/action',{id:crypto.randomUUID(),type:'reset',expectedVersion:s.version},{origin:'https://other.example'});assert.equal(crossOrigin.status,403)
console.log('PASS passwordless state and actions, start-to-device, idempotent retry, stale rejection, pause, resume, reset, refresh, device auth, origin check')
