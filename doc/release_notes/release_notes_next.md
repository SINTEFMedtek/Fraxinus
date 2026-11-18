# Fraxinus release notes — draft for the next release

_Changes since v26.09. The version (v26.11 or v26.12) is not decided yet: rename this file to `release_notes_vYY.MM.md` before the first release candidate is tagged ([CustusX#75](https://gitlab.sintef.no/custusx/custusx/-/issues/75))._

<!-- To check before the release:
- The NDI tracking plugin is now open source and built by default. Check that tracking works in the open-source Fraxinus build on Ubuntu 24.04, and if so remove the CustusX#30 known issue from the next release notes, as this draft does.
-->

## New Features

| Key | Summary | Release Note |
|---|---|---|
| [Fraxinus#53](https://gitlab.sintef.no/custusx/fraxinus/-/issues/53) | Turn arrows in the virtual bronchoscopy | The virtual bronchoscopy shows GPS-style turn arrows toward the target instead of route lines, and no longer shows the full centerline tree. |
| [Fraxinus#51](https://gitlab.sintef.no/custusx/fraxinus/-/issues/51) | Bronchoscope-like virtual bronchoscopy | The virtual bronchoscopy uses a 110 degree view angle, and its light adjusts to the airway size like a bronchoscope's auto-exposure, with distant branches darker. The navigation step uses the same fly-through camera style. |
| [Fraxinus#49](https://gitlab.sintef.no/custusx/fraxinus/-/issues/49) | Airway radius along the centerline | The airway radius is stored for each point of the airway centerline, also for existing patients. |
| [CustusX#55](https://gitlab.sintef.no/custusx/custusx/-/issues/55) | NDI tracking in the open-source build | NDI tracking (Aurora and Polaris) is now part of CustusX, so the open-source Fraxinus build can track NDI tools. The Ubuntu install script sets up USB access to NDI devices ([CustusX#61](https://gitlab.sintef.no/custusx/custusx/-/issues/61)). |
| [CustusX#70](https://gitlab.sintef.no/custusx/custusx/-/issues/70) | Data added without a patient | Fraxinus warns when data is stored without a patient, and offers to save it as a patient when quitting. |
| [CustusX#62](https://gitlab.sintef.no/custusx/custusx/-/issues/62) | Help widget | The help button toggles the help widget, and the help follows the active widget. |
| [CustusX#54](https://gitlab.sintef.no/custusx/custusx/-/issues/54) | No ITK dependency | The centerline filter and the bronchoscopy (centerline) registration use VTK and Eigen instead of ITK. Registered positions can differ by up to 0.03 mm from earlier versions. |

## Bugfixes

| Key | Summary | Release Note |
|---|---|---|
| [CustusX#60](https://gitlab.sintef.no/custusx/custusx/-/issues/60) | Airway branch generations | Small spurs and loose fragments in the airway centerline no longer become extra branches and generations. Route to target, the virtual bronchoscopy, lung lobe marking and the bronchoscopy registration use the cleaned branch tree, so branch numbers and generations can differ from earlier versions for the same patient. |
| [Fraxinus#52](https://gitlab.sintef.no/custusx/fraxinus/-/issues/52) | Crash after a profile change | Entering the virtual bronchoscopy after changing profile no longer crashes Fraxinus. |
| [Fraxinus#50](https://gitlab.sintef.no/custusx/fraxinus/-/issues/50) | EBUS simulator without tracking | The EBUS simulator starts without a tracking system, and Fraxinus warns when no tracking system accepts the tool configuration. |
| [Fraxinus#47](https://gitlab.sintef.no/custusx/fraxinus/-/issues/47) | Lung lobes missing for later patients | Lung Lobes is processed again for each patient, not only the first one in a session. |
| [Fraxinus#46](https://gitlab.sintef.no/custusx/fraxinus/-/issues/46) | "Select all" out of sync | The "Select all" segmentation checkbox follows the selected structures after switching patient. |
| [CustusX#58](https://gitlab.sintef.no/custusx/custusx/-/issues/58) | Segmentation crash | A segmentation filter no longer crashes when its Python environment has to be created. |
| [CustusX#63](https://gitlab.sintef.no/custusx/custusx/-/issues/63) | DICOM import table | The last row of the import series table is no longer hidden behind the horizontal scrollbar. |

## Known Issues

| Key | Summary | Release Note |
|---|---|---|
| [CustusX#42](https://gitlab.sintef.no/custusx/custusx/-/issues/42) | Windows testing coverage | The Windows build has not been as thoroughly tested and verified as the Ubuntu builds. Ubuntu remains the primary, best-tested platform. |
