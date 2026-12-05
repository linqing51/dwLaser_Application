# Patient Info HTML · 2026-12-02

This version implements the final confirmed bilingual rules. Both languages use the same application and data model. This document supersedes the earlier source README.

## Run and build

The delivered English/index.html and Chinese/index.html run offline by double-clicking. Keep each assets folder beside its HTML. The UI is 1024 × 600. Demo controls are below the screen; turn off Actual Size to fit a smaller browser window.

For source changes: Node >=22.13, install dependencies from package.json/pnpm-lock.yaml, then run `npm run typecheck`, `npm test`, `npm run build`, and `node scripts/package-engineer.mjs`. Build output is in dist; the packaging script writes both languages beside source. No installation is needed to view the delivered HTML.

## Capacity-bar preview

The patient-list header replaces the PATIENT INFO/count label with a compact storage indicator between the page title and USB Transfer. English: Storage used 68% / Available. Chinese: 已用容量68% / 可继续存储. The value is explicitly illustrative, is not derived from patient/record counts, and does not change save or capacity rules. Firmware must supply actual usage and whether a write can proceed. A note outside the device screen identifies this limitation.

## Final behavior

- Device storage holds patients and treatment records. There is no fixed patient count or records-per-patient cap. Firmware controls the real shared storage capacity; this HTML does not estimate bytes or create a substitute numeric limit. A simulated device storage failure exercises failed writes without data loss.
- Both lists show five rows per page with Previous/Next. Pages grow with the number of records. Sample Ankita AR 0002 starts with ten records; ten is not a limit.
- Patient name is required and limited to 18 characters including spaces. Age is optional; if supplied, a whole number from 1 to 150. Gender is optional: Male/Female start unselected; selecting the other option switches; selecting the current option clears it. Matching names are allowed and never automatically merged.
- Pre-treatment registration uses Save Patient. Success returns to the patient list and locates the new patient without changing the prior selection. The doctor explicitly selects a patient. Registration alone creates no treatment record.
- Edit Patient save/cancel returns to that patient's history. Validation/write failure stays in the edit form. Patient ID and treatment history remain unchanged.
- During a pending treatment, Edit Patient remains at its normal history-page position and is disabled. Manage Records opens the current review patient's history directly. Back to Review restores the pending review. Deleting an old record does not change the pending snapshot.
- Patient list row actions are Treatment Records, Delete Patient, Select Patient. A selected patient can be deleted after confirmation. Deletion clears its selection; a pending treatment snapshot remains and must be assigned explicitly before saving.
- USB Transfer is offered only on the patient list. The USB page has no connected-drive label and no automatic backup preview/count. Import remains actionable until clicked, except while a treatment is pending.
- Export copies all saved records to the selected simulated USB, retaining the device archive and current patient selection. Cancel/failure retains both previous archives. Export does not include an unsaved treatment. It may replace the USB's existing backup after confirmation.
- Import confirmation only warns that the device archive will be replaced; it does not read or display backup counts first. Confirm starts simulated progress. The complete archive is validated before replacement; failure or USB disconnection preserves the device archive. Success replaces the entire archive and clears patient selection. Import never merges, truncates, or silently drops records.
- Age/name/schema/ID/record validation also applies to imports. Display IDs and stable internal identities survive cross-device transfer. The local numbering counter never moves backward. Device serial information stays in stored records but is not shown in history rows.
- USB B initially contains two fictional patients with one treatment record each. Devices A/B/C have independent simulated archives.
- Footswitch release pauses output; Standby ends the session. A session with output returns to the parameter-screen background before opening review. A zero-output session creates no record. Saving or explicitly discarding resolves the pending record.
- The initial patient-icon highlight clears when adjusting a parameter, opening patients, or entering Ready. Returning to parameters does not rearm it until simulated restart.
- Factory reset is outside this HTML demonstration.

## Files and limitations

app/page.tsx: bilingual UI and interactions. lib/demo-model.mjs: state transitions and archive validation. lib/i18n.mjs: English/Chinese text. app/globals.css: fixed-screen layout. tests/: model, language, and layout checks.

All data, USB activity, and import progress are in-memory demonstrations. No physical USB, filesystem archive, laser, or embedded hardware is accessed. Refreshing the page resets the simulation; Restart Demo Device keeps saved simulated archives. Real capacity management and physical write/verification belong to firmware.

This update is the interactive HTML reference. RGB565 image conversion, PSD editing, and pairs of whole-screen button-state PNGs are separate image deliverables. Dynamic text remains visible in HTML. The PNG production rule remains: static elements in the image; dynamic text provided by firmware.

## Save confirmation

After a treatment record is successfully written, a Record Saved card displays the actual saved patient name and ID, followed by Treatment record saved to this patient. It returns to parameter settings after three seconds, or immediately on click. Patient selection remains cleared. Failed saves stay in review without showing success.
