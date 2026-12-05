import test from 'node:test';
import assert from 'node:assert/strict';
import { initialState, reducer, paginate, PAGE_SIZE, archiveError } from '../lib/demo-model.mjs';
const run = (s, ...actions) => actions.reduce(reducer, s);
const treat = s => run(s, { type: 'START' }, { type: 'PEDAL', down: true }, { type: 'TICK', dt: 2 },
  { type: 'STOP', timestamp: '2026-11-12T06:30:00.000Z' }, { type: 'SHOW_REVIEW' });
const sized = count => {
  const s = initialState();
  const patients = Array.from({ length: count }, (_, i) => ({ uid: `patient-${i}`, id: `AR ${String(i + 1).padStart(4, '0')}`,
    name: `Patient ${i + 1}`, age: '', gender: '', date: '', records: [] }));
  return { ...s, patients, nextPatientNumber: count + 1,
    deviceArchives: { ...s.deviceArchives, A: { ...s.deviceArchives.A, patients, nextPatientNumber: count + 1 } } };
};
const register = (s, name) => run(s, { type: 'PATIENT' }, { type: 'NEW' },
  { type: 'FORM', key: 'name', value: name }, { type: 'SAVE' });

test('patient and record counts have no hard-coded limits', () => {
  const saved = register(sized(800), 'Extra Patient');
  assert.equal(saved.view, 'list');
  assert.equal(saved.patients.length, 801);
  assert.equal(saved.focusPatientId, 'AR 0801');
  assert.equal(saved.selectedId, null);
  const selected = run(initialState(), {type:'PATIENT'}, {type:'SELECT',id:'AR 0002'});
  const review = treat(selected);
  const recordSaved = reducer(review, {type:'SAVE'});
  assert.equal(recordSaved.view, 'success');
  assert.equal(recordSaved.patients.find(p=>p.id==='AR 0002').records.length, 11);
  assert.deepEqual(recordSaved.patients.find(p=>p.id==='AR 0002').records.at(-1), review.pending);
  assert.equal(reducer(recordSaved, {type:'SAVE'}), recordSaved);
});

test('device write failure preserves a large archive and the pending treatment', () => {
  const review = run(treat(sized(800)), {type:'FORM',key:'name',value:'New Patient'}, {type:'DEVICE_WRITE_ERROR',value:true});
  const failed = reducer(review, {type:'SAVE'});
  assert.equal(failed.pending, review.pending);
  assert.equal(failed.deviceArchives, review.deviceArchives);
  assert.ok(failed.error);
  const saved = run(failed, {type:'DEVICE_WRITE_ERROR',value:false}, {type:'SAVE'});
  assert.equal(saved.view, 'success');
  assert.equal(saved.patients.length, 801);
});

test('18-character names are accepted, 19 are rejected for creation and editing without truncation', () => {
  for (const name of ['A'.repeat(18), 'A'.repeat(8) + ' ' + 'B'.repeat(9)]) {
    const s = register(initialState(), name);
    assert.equal(s.view, 'list');
    assert.equal(s.patients.at(-1).name, name);
  }
  for (const name of ['A'.repeat(19), 'A'.repeat(18) + ' ']) {
    const s = initialState();
    const rejected = register(s, name);
    assert.match(rejected.error, /18 characters/);
    assert.equal(rejected.form.name, name);
    assert.equal(rejected.deviceArchives, s.deviceArchives);
    const edited = run(s, { type: 'PATIENT' }, { type: 'EDIT_PATIENT', id: 'AR 0001' },
      { type: 'FORM', key: 'name', value: name }, { type: 'SAVE' });
    assert.equal(edited.deviceArchives, s.deviceArchives);
    assert.match(edited.error, /18 characters/);
  }
});

test('large valid archives import without a patient or record cap', () => {
  const s = sized(800);
  s.patients[0].name = 'A'.repeat(18);
  s.patients[0].records = initialState().patients.find(p => p.id === 'AR 0002').records;
  assert.equal(archiveError(s.deviceArchives.A), '');
  const ready = { ...s, view: 'transfer', volumes: { ...s.volumes, A: structuredClone(s.deviceArchives.A) } };
  const imported = run(ready, { type: 'REQUEST_IMPORT' }, { type: 'CONFIRM_IMPORT' }, ...Array.from({length:4},()=>({type:'IMPORT_TICK'})));
  assert.equal(imported.error, '');
  assert.equal(imported.patients.length, 800);
  assert.equal(imported.patients[0].records.length, 10);
});

test('ten records occupy exactly two pages of five; deletions clamp the current page', () => {
  const records = initialState().patients.find(p => p.id === 'AR 0002').records;
  const one = paginate(records, 0, PAGE_SIZE.records);
  const two = paginate(records, 1, PAGE_SIZE.records);
  assert.equal(one.pages, 2);
  assert.equal(two.pages, 2);
  assert.equal(one.items.length, 5);
  assert.equal(two.items.length, 5);
  assert.deepEqual([...one.items, ...two.items], records);
  assert.equal(paginate(records.slice(0, 5), 1, PAGE_SIZE.records).page, 0);
  assert.equal(paginate([], 3, PAGE_SIZE.records).page, 0);
  assert.equal(paginate([], 3, PAGE_SIZE.records).pages, 1);
  const tenPatients = sized(10).patients;
  const patientPageOne = paginate(tenPatients, 0, PAGE_SIZE.patients);
  const patientPageTwo = paginate(tenPatients, 1, PAGE_SIZE.patients);
  assert.equal(patientPageOne.pages, 2);
  assert.equal(patientPageOne.items.length, 5);
  assert.equal(patientPageTwo.items.length, 5);
  assert.deepEqual([...patientPageOne.items, ...patientPageTwo.items], tenPatients);
  const patients = sized(380).patients;
  const pages = Array.from({ length: Math.ceil(380 / PAGE_SIZE.patients) }, (_, i) => paginate(patients, i, PAGE_SIZE.patients).items).flat();
  assert.deepEqual(pages, patients);
});
