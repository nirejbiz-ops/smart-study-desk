import assert from 'node:assert/strict'
import {spawn} from 'node:child_process'
const base='http://127.0.0.1:8787'
async function api(path,body){const r=await fetch(base+path,{method:body?'POST':'GET',headers:{origin:base,'content-type':'application/json'},body:body?JSON.stringify(body):undefined});return {status:r.status,data:await r.json()}}
let state=(await api('/api/state')).data.state
async function action(type){const r=await api('/api/action',{id:crypto.randomUUID(),type,expectedVersion:state.version});assert.equal(r.status,200);state=r.data.state}
await action('reset')
const child=spawn(process.execPath,['simulator/device.mjs'],{stdio:['pipe','pipe','inherit']});let log='';child.stdout.on('data',chunk=>{log+=chunk.toString()})
async function until(pattern,timeout=10000){const start=Date.now();while(!pattern.test(log)){if(Date.now()-start>timeout)throw Error(`Timed out waiting for ${pattern}: ${log}`);await new Promise(r=>setTimeout(r,100))}}
try{await action('start');await until(/DISPLAY \| online \| FOCUS \d\d:\d\d \| running/);child.stdin.write('offline\n');await until(/DISPLAY \| offline \| FOCUS \d\d:\d\d \| running/);child.stdin.write('online\n');await until(/Network reconnected[\s\S]*DISPLAY \| online \| FOCUS/);await action('pause');await until(/DISPLAY \| online \| FOCUS \d\d:\d\d \| paused/);await action('resume');await until(/DISPLAY \| online \| FOCUS \d\d:\d\d \| running/);await action('reset');console.log('PASS simulated display start, offline countdown, reconnect, pause, resume, reset')}finally{child.kill()}
