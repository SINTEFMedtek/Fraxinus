# Fraxinus release notes — v26.12

_Changes since v26.09_

The virtual bronchoscopy looks more like a real bronchoscopy, with cartilage rings, blood vessels and darker distant airways. Fraxinus laptops on Ubuntu 20.04 can be upgraded to Ubuntu 22.04 with a guided script.

## New Features

| Key | Summary | Release Note |
|---|---|---|
| [Fraxinus#58](https://gitlab.sintef.no/custusx/fraxinus/-/issues/58) | Upgrade script for Ubuntu 20.04 laptops | A Fraxinus laptop on Ubuntu 20.04 is upgraded to Ubuntu 22.04 and Fraxinus is installed by running one line in a terminal again after each restart. The script installs the updates, makes room in /boot, guides the user through the release upgrade and the Secure Boot key for the NVIDIA driver, and checks that the driver works before it installs Fraxinus. A new page on the website, linked from Installation, describes the upgrade. |
| [Fraxinus#54](https://gitlab.sintef.no/custusx/fraxinus/-/issues/54) | Airway walls with cartilage rings | The virtual bronchoscopy shows the airway walls with cartilage rings and sharper carinas. The detailed walls are made in the background when the airway walls are added or changed; until then the plain airway walls are shown. |
| [Fraxinus#55](https://gitlab.sintef.no/custusx/fraxinus/-/issues/55) | Blood vessels and mucosa on the airway walls | The airway walls in the virtual bronchoscopy show blood vessels, a fine mucosa relief and wet highlights. |
| [Fraxinus#56](https://gitlab.sintef.no/custusx/fraxinus/-/issues/56) | Darker distant airways | Distant airways in the virtual bronchoscopy are darker, as in real bronchoscopy, and the carina ridges are brighter. PET is no longer shown in the fly-through view of the virtual bronchoscopy, as it gives no depth cues there; it is still shown in the other views. |
| [Fraxinus#53](https://gitlab.sintef.no/custusx/fraxinus/-/issues/53) | Turn arrows in the virtual bronchoscopy | The virtual bronchoscopy shows GPS-style turn arrows toward the target instead of route lines, and no longer shows the full centerline tree. |
| [Fraxinus#51](https://gitlab.sintef.no/custusx/fraxinus/-/issues/51) | Bronchoscope-like virtual bronchoscopy | The virtual bronchoscopy uses a 110 degree view angle, and its light adjusts to the airway size like a bronchoscope's auto-exposure, with distant branches darker. |
| [Fraxinus#49](https://gitlab.sintef.no/custusx/fraxinus/-/issues/49) | Airway radius along the centerline | The airway radius is stored for each point of the airway centerline, also for existing patients. |
| [CustusX#70](https://gitlab.sintef.no/custusx/custusx/-/issues/70) | Data added without a patient | Fraxinus warns when data is stored without a patient, and offers to save it as a patient when quitting. |
| [CustusX#62](https://gitlab.sintef.no/custusx/custusx/-/issues/62) | Help widget | The help button toggles the help widget, and the help follows the active widget. |
| [CustusX#54](https://gitlab.sintef.no/custusx/custusx/-/issues/54) | No ITK dependency | The centerline filter uses VTK and Eigen instead of ITK. |
| [CustusX#76](https://gitlab.sintef.no/custusx/custusx/-/issues/76) | DICOM import and PET placement | The import dialog lists the series of all folders while they are read, with progress and a larger preview. Fraxinus selects the CT and PET series itself only when the choice is clear, and otherwise waits for the user. Cancel in the import dialog stops the reading, and nothing read is imported. The PET registration first matches the lungs of the PET CT and the thorax CT, so a whole-body PET CT is placed correctly, and the PET CT and PET keep their parents under the thorax CT. After the registration, the lungs of the PET CT and the thorax CT are compared. If they overlap too little, the registration is run again from the volume centers and the better result is kept; if neither is good, the PET row says "Check the registration". |
| [CustusX#58](https://gitlab.sintef.no/custusx/custusx/-/issues/58) | TotalSegmentator in the installer | The installer uses CustusX's shared TotalSegmentator script, the Windows installer also downloads the total_fast weights, and the installer's summary warns when TotalSegmentator, or some of its weights, could not be installed. |

## Bugfixes

| Key | Summary | Release Note |
|---|---|---|
| [Fraxinus#57](https://gitlab.sintef.no/custusx/fraxinus/-/issues/57) | Install on Ubuntu 22.04 | The install script installs `libmd4c0`, without which Fraxinus didn't start on Ubuntu 22.04 and 24.04, and lists any other missing library. An existing swap file, such as Ubuntu's own 2 GB one, no longer stops the install: it is enlarged to 10 GB. The desktop shortcut is created even if an optional step, such as a model download or the swap, fails, and those failures are listed at the end. |
| [CustusX#60](https://gitlab.sintef.no/custusx/custusx/-/issues/60) | Airway branch generations | Small spurs and loose fragments in the airway centerline no longer become extra branches and generations. Route to target, the virtual bronchoscopy and lung lobe marking use the cleaned branch tree, so branch numbers and generations can differ from earlier versions for the same patient. |
| [Fraxinus#52](https://gitlab.sintef.no/custusx/fraxinus/-/issues/52) | Crash after a profile change | Entering the virtual bronchoscopy after changing profile no longer crashes Fraxinus. |
| [Fraxinus#47](https://gitlab.sintef.no/custusx/fraxinus/-/issues/47) | Lung lobes missing for later patients | Lung Lobes is processed again for each patient, not only the first one in a session. |
| [Fraxinus#46](https://gitlab.sintef.no/custusx/fraxinus/-/issues/46) | "Select all" out of sync | The "Select all" segmentation checkbox follows the selected structures after switching patient. |
| [CustusX#58](https://gitlab.sintef.no/custusx/custusx/-/issues/58) | Segmentation crash | A segmentation filter no longer crashes when its Python environment has to be created. |
| [CustusX#63](https://gitlab.sintef.no/custusx/custusx/-/issues/63) | DICOM import table | The last row of the import series table is no longer hidden behind the horizontal scrollbar. |
| [CustusX#46](https://gitlab.sintef.no/custusx/custusx/-/issues/46) | Old manually downloaded tarball used | The installers are published under a name with the version, so the install script no longer uses an older `Fraxinus` tarball that the browser kept in the download folder. Scripts that download the installer must use the new name. |
| [Fraxinus#49](https://gitlab.sintef.no/custusx/fraxinus/-/issues/49) | Buttons in the virtual bronchoscopy | The Anyplane and ACS buttons in the virtual bronchoscopy step work on the first click. |

## Changed

| Key | Summary | Release Note |
|---|---|---|
| [Fraxinus#48](https://gitlab.sintef.no/custusx/fraxinus/-/issues/48) | Website | The user guide and the installation instructions on the website are updated, with the Windows installation, copy buttons for the commands, and icons of the workflow steps. |

## Known Issues

| Key | Summary | Release Note |
|---|---|---|
| [CustusX#42](https://gitlab.sintef.no/custusx/custusx/-/issues/42) | Windows testing coverage | The Windows build has not been as thoroughly tested and verified as the Ubuntu builds. Ubuntu remains the primary, best-tested platform. |

<details>
<summary>Internal changes not included above (CI/build/tooling)</summary>

- CustusX#51 — The Ubuntu 20.04 CI jobs were disabled, the rest moved to Ubuntu 24.04, and the retired build folders removed from the runners
- CustusX#54 — ITK is no longer fetched for the build without IGSTK
- CustusX#55 — The build scripts replace a nested clone of a plugin that moved into a repository, and keep their copy of cxRepoHandler.py in sync with CustusX
- CustusX#8 — Pinpoint uses the extra airway point helpers of RouteToTarget
- CustusS#437 — Boost smart pointers replaced with the std ones
- Fraxinus#43 — The README describes the contribution workflow: GitLab is the primary repository, and GitHub takes issues and pull requests
- Fraxinus#58 — A CI job tests the state detection of the upgrade script, with shellcheck
- CustusX#75 — The release notes draft is kept up to date in the branch of each change
- Fraxinus#56 — No IGSTK in the CI builds, and Fraxinus has its own CustusX checkout in CI
- CustusX#48 — File dialogs open on macOS again (macOS is not released yet)

</details>
