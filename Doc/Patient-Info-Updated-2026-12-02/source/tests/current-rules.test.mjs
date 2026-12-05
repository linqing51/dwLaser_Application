import test from 'node:test';
import assert from 'node:assert/strict';
import {initialState, reducer, archiveError, paginate} from '../lib/demo-model.mjs';
const run=(s,...a)=>a.reduce(reducer,s);
const transfer=()=>run(initialState(),{type:'PATIENT'},{type:'TRANSFER'});
const finish=s=>run(s,...Array.from({length:4},()=>({type:'IMPORT_TICK'})));

test('USB is checked on demand, progress never modifies the archive before success',()=>{
 let s=transfer();
 assert.equal(s.error,'');
 s=reducer(s,{type:'REQUEST_IMPORT'});
 assert.equal(s.transferConfirm,'import');
 assert.equal(s.error,'');
 const busy=reducer(s,{type:'CONFIRM_IMPORT'});
 assert.equal(busy.transferProgress,0);
 for(const a of [{type:'BACK'},{type:'CONFIRM_IMPORT'},{type:'DEVICE',id:'B'},{type:'RESTART'}]) assert.equal(reducer(busy,a),busy);
 let progress=busy;
 for(const value of [25,50,75]){
  progress=reducer(progress,{type:'IMPORT_TICK'});
  assert.equal(progress.transferProgress,value);
  assert.equal(progress.deviceArchives,busy.deviceArchives);
 }
 const failed=reducer(progress,{type:'IMPORT_TICK'});
 assert.match(failed.error,/No patient backup/);
 assert.equal(failed.transferProgress,null);
 assert.equal(failed.deviceArchives,busy.deviceArchives);
 const source=run(transfer(),{type:'USB_DRIVE',id:'B'},{type:'REQUEST_IMPORT'},{type:'CONFIRM_IMPORT'});
 const success=finish(source);
 assert.equal(success.error,'');
 assert.equal(success.transferProgress,null);
 assert.equal(success.patients.length,2);
 assert.equal(success.patients.reduce((n,p)=>n+p.records.length,0),2);
 assert.match(success.notice,/100%/);
 assert.deepEqual(success.patients,source.volumes.B.patients);
});
test('disconnecting or swapping USB during import retains the existing archive',()=>{
 const busy=run(transfer(),{type:'USB_DRIVE',id:'B'},{type:'REQUEST_IMPORT'},{type:'CONFIRM_IMPORT'},{type:'IMPORT_TICK'});
 for(const a of [{type:'USB_DRIVE',id:null},{type:'USB_DRIVE',id:'A'},{type:'USB',value:false}]){
  const stopped=reducer(busy,a);
  assert.equal(stopped.transferProgress,null);
  assert.match(stopped.error,/Import canceled/);
  assert.equal(stopped.deviceArchives,busy.deviceArchives);
  assert.equal(finish(stopped).patients,busy.patients);
 }
});
test('optional age accepts blank and 1–150 and rejects invalid import ages',()=>{
 for(const age of ['', '1','150']){
  const saved=run(initialState(),{type:'PATIENT'},{type:'NEW'},{type:'FORM',key:'name',value:'Age Example'},{type:'FORM',key:'age',value:age},{type:'SAVE'});
  assert.equal(saved.view,'list');
  assert.equal(saved.patients.at(-1).age,age);
  assert.equal(archiveError(saved.deviceArchives.A),'');
 }
 for(const age of ['0','151','-1','1.5','x']){
  const a=structuredClone(initialState().deviceArchives.A);a.patients[0].age=age;
  assert.ok(archiveError(a));
 }
});
test('profile save and cancel target the original patient history; write failure stays in the form',()=>{
 const list=reducer(initialState(),{type:'PATIENT'});
 const edit=run(list,{type:'EDIT_PATIENT',id:'AR 0002'},{type:'FORM',key:'name',value:'Corrected Name'});
 for(const action of ['SAVE','BACK']){
  const returned=reducer(edit,{type:action});
  assert.equal(returned.view,'list');
  assert.equal(returned.historyPatientId,'AR 0002');
  assert.equal(returned.formPatientId,null);
  assert.equal(returned.patients.find(p=>p.id==='AR 0002').name,action==='SAVE'?'Corrected Name':'Ankita');
 }
 const failed=run(edit,{type:'DEVICE_WRITE_ERROR',value:true},{type:'SAVE'});
 assert.equal(failed.view,'edit');assert.equal(failed.form.name,'Corrected Name');assert.equal(failed.deviceArchives,list.deviceArchives);
});
test('export is a copy and does not require writing the internal archive',()=>{
 const s=run(initialState(),{type:'PATIENT'},{type:'SELECT',id:'AR 0002'},{type:'PATIENT'},{type:'TRANSFER'},{type:'DEVICE_WRITE_ERROR',value:true});
 const exported=run(s,{type:'REQUEST_EXPORT'},{type:'CONFIRM_EXPORT'});
 assert.equal(exported.error,'');assert.equal(exported.deviceArchives,s.deviceArchives);assert.equal(exported.selectedId,s.selectedId);
 assert.deepEqual(exported.volumes.A,s.deviceArchives.A);
});
test('history continues beyond two pages at five records per page',()=>{
 const records=Array.from({length:37},(_,i)=>i);
 assert.equal(paginate(records,7,5).pages,8);
 assert.deepEqual(paginate(records,7,5).items,[35,36]);
});

test('successful treatment receipt identifies the actual saved patient and clears on return',()=>{
 const treat=s=>run(s,{type:'START'},{type:'PEDAL',down:true},{type:'TICK',dt:2},{type:'STOP'},{type:'SHOW_REVIEW'});
 const existing=treat(run(initialState(),{type:'PATIENT'},{type:'SELECT',id:'AR 0002'}));
 const fresh=run(treat(initialState()),{type:'FORM',key:'name',value:' New Patient '});
 for(const [review,name,id] of [[existing,'Ankita','AR 0002'],[fresh,'New Patient','AR 0011']]){
  const failed=run(review,{type:'DEVICE_WRITE_ERROR',value:true},{type:'SAVE'});
  assert.equal(failed.view,'edit');assert.equal(failed.savedPatient,null);
  const saved=reducer(review,{type:'SAVE'});
  assert.equal(saved.view,'success');assert.deepEqual(saved.savedPatient,{name,id});
  assert.equal(saved.selectedId,null);assert.equal(saved.pending,null);
  assert.deepEqual(saved.patients.find(p=>p.id===id).records.at(-1),review.pending);
  const returned=reducer(saved,{type:'BACK'});
  assert.equal(returned.view,'main');assert.equal(returned.savedPatient,null);assert.equal(returned.selectedId,null);
 }
});
