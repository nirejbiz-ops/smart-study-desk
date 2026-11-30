import assert from 'node:assert/strict'
import {spawnSync} from 'node:child_process'
const base='http://127.0.0.1:8787',origin=base
async function call(path,body){const r=await fetch(base+path,{method:body?'POST':'GET',headers:{origin,'content-type':'application/json'},body:body?JSON.stringify(body):undefined});return {status:r.status,body:await r.json()}}
let s=(await call('/api/state')).body.state
async function action(type){const result=await call('/api/action',{id:crypto.randomUUID(),type,expectedVersion:s.version});assert.equal(result.status,200,JSON.stringify(result.body));s=result.body.state}
await action('start');const before=s.version
const sql=`UPDATE timer_state SET end_at=${Date.now()-1000} WHERE id=1`
const cli=spawnSync(process.execPath,['node_modules/wrangler/bin/wrangler.js','d1','execute','smart-study-desk','--local','--command',sql],{encoding:'utf8'});assert.equal(cli.status,0,cli.stderr)
s=(await call('/api/state')).body.state;assert.equal(s.phase,'break');assert.equal(s.version,before+1)
const again=(await call('/api/state')).body.state;assert.equal(again.version,s.version)
await action('reset');console.log('PASS phase completion exactly once; break persisted; reset')
