/*=========================================================================
This file is part of CustusX, an Image Guided Therapy Application.

Copyright (c) SINTEF Department of Medical Technology.
All rights reserved.

CustusX is released under a BSD 3-Clause license.

See Lisence.txt (https://github.com/SINTEFMedtek/CustusX/blob/master/License.txt) for details.
=========================================================================*/

#include "cxFraxinusAirwayWalls.h"
#include <vtkPolyData.h>
#include <vtkImageData.h>
#include "cxMesh.h"
#include "cxPatientModelService.h"
#include "cxSettings.h"
#include "cxLogger.h"
#include "cxAirwayWallDetail.h"
#include <QtConcurrent>
#include "cxSessionStorageService.h"
#include "cxImage.h"
#include "cxAirwaysFromCenterline.h"
#include "cxBranchList.h"
#include "cxRegistrationTransform.h"
#include "cxEnumConversion.h"
#include "cxFraxinusSettingKeys.h"
#include "cxTypeConversions.h"
#include <vtkUnsignedCharArray.h>
#include <vtkFieldData.h>
#include <vtkDataArray.h>
#include <vtkCellData.h>
#include <vtkPointData.h>
#include <cmath>
#include <vtkStringArray.h>

namespace cx
{

namespace
{
const char* sourceFingerprintArrayName = "AirwayWallSource";

QString storedSourceFingerprint(vtkPolyDataPtr detailed)
{
	vtkStringArray* array = detailed ? vtkStringArray::SafeDownCast(detailed->GetFieldData()->GetAbstractArray(sourceFingerprintArrayName)) : nullptr;
	return (array && array->GetNumberOfValues() > 0) ? QString::fromStdString(array->GetValue(0)) : QString();
}

AIRWAY_WALL_DEBUG_COLORING debugColoringFromSettings()
{
	QString value = settings()->value(FraxinusAirwayWalls::debugColoringSettingKey(), "none").toString().toLower();
	AIRWAY_WALL_DEBUG_COLORING retval = awdcNONE;
	if(value == "theta")
	{
		retval = awdcTHETA;
	}
	else if(value == "s")
	{
		retval = awdcS;
	}
	else if(value == "generation")
	{
		retval = awdcGENERATION;
	}
	return retval;
}

/// Sum of the colors of the airway walls, which are integers and survive saving and loading exactly
QString colorChecksum(vtkPolyDataPtr airwayWalls)
{
	double sum = 0;
	for(vtkDataArray* array : {airwayWalls->GetPointData()->GetScalars(), airwayWalls->GetCellData()->GetScalars()})
	{
		vtkUnsignedCharArray* colors = vtkUnsignedCharArray::SafeDownCast(array);
		const unsigned char* values = colors ? colors->GetPointer(0) : nullptr;
		vtkIdType count = colors ? colors->GetNumberOfValues() : 0;
		for(vtkIdType i = 0; i < count; ++i)
		{
			sum += values[i];
		}
	}
	return QString::number(sum, 'f', 0);
}

/// The sizes, the colors and the extent to 0.05 mm, as saving and loading changes the coordinates slightly
bool isSameFingerprint(const QStringList& a, const QStringList& b)
{
	bool retval = a.size() == 9 && b.size() == 9 && a[0] == b[0] && a[1] == b[1] && a[8] == b[8];
	for(int i = 2; retval && i < 8; ++i)
	{
		bool okA = false;
		bool okB = false;
		double difference = std::abs(a[i].toDouble(&okA) - b[i].toDouble(&okB));
		retval = okA && okB && difference <= 0.05;
	}
	return retval;
}

double settingsValue(QString name, double defaultValue)
{
	return settings()->value("Fraxinus/airwayWall" + name, defaultValue).toDouble();
}

/// Parameters can be tuned in the settings file. Delete the detailed airway walls to recreate them.
AirwayWallDetailParameters parametersFromSettings()
{
	AirwayWallDetailParameters retval;
	retval.ringPitch = settingsValue("RingPitch", retval.ringPitch);
	retval.ringWidth = settingsValue("RingWidth", retval.ringWidth);
	retval.ringAmplitude = settingsValue("RingAmplitude", retval.ringAmplitude);
	retval.membranousAngle = settingsValue("MembranousAngle", retval.membranousAngle);
	retval.foldAmplitude = settingsValue("FoldAmplitude", retval.foldAmplitude);
	retval.surfaceSmoothing = settingsValue("SurfaceSmoothing", retval.surfaceSmoothing);
	retval.carinaSharpening = settingsValue("CarinaSharpening", retval.carinaSharpening);
	retval.colorStrength = settingsValue("ColorStrength", retval.colorStrength);
	retval.colorVariation = settingsValue("ColorVariation", retval.colorVariation);
	retval.seed = static_cast<unsigned int>(settingsValue("Seed", retval.seed));
	retval.debugColoring = debugColoringFromSettings();
	return retval;
}
} // namespace

/// Debug coloring of the detailed airway walls: none, theta, s or generation. Delete the detailed mesh to recreate it.
QString FraxinusAirwayWalls::debugColoringSettingKey()
{
	return "Fraxinus/airwayWallDebugColoring";
}

bool FraxinusAirwayWalls::isDetailEnabled()
{
	return settings()->value(FraxinusSettingKeys::airwayWallDetail(), true).toBool();
}

MeshPtr FraxinusAirwayWalls::insertDetailedAirwayWalls(PatientModelServicePtr patient, MeshPtr airwayWalls, vtkPolyDataPtr detailedPolyData)
{
	// The airway walls it was made from, as they may be recreated with the same uid
	vtkSmartPointer<vtkStringArray> source = vtkSmartPointer<vtkStringArray>::New();
	source->SetName(sourceFingerprintArrayName);
	source->InsertNextValue(sourceFingerprint(airwayWalls->getVtkPolyData()).toStdString());
	detailedPolyData->GetFieldData()->AddArray(source);
	QString uid = airwayWalls->getUid() + "_detailed";
	MeshPtr retval = patient->createSpecificData<Mesh>(uid, uid);
	retval->setVtkPolyData(detailedPolyData);
	retval->setColor(airwayWalls->getColor());
	retval->setUseColorFromPolydataScalars(true);
	retval->get_rMd_History()->setParentSpace(airwayWalls->getUid());
	retval->get_rMd_History()->setRegistration(airwayWalls->get_rMd());
	retval->setOrganType(otAIRWAYS_ENHANCED_DETAILED);
	retval->setName(enum2string(otAIRWAYS_ENHANCED_DETAILED));
	patient->insertData(retval, true);
	removeDetailedAirwayWalls(patient, uid); // made from earlier airway walls
	CX_LOG_INFO() << "Created airway walls with cartilage rings: " << detailedPolyData->GetNumberOfPoints() << " points";
	return retval;
}

void FraxinusAirwayWalls::removeDetailedAirwayWalls(PatientModelServicePtr patient, QString exceptUid)
{
	std::map<QString, MeshPtr> meshes = patient->getDataOfType<Mesh>();
	for(std::map<QString, MeshPtr>::iterator iter = meshes.begin(); iter != meshes.end(); ++iter)
	{
		if(iter->second && iter->second->getOrganType() == otAIRWAYS_ENHANCED_DETAILED && iter->first != exceptUid)
		{
			patient->removeData(iter->first);
		}
	}
}

/// The detailed airway walls if enabled and made from the current airway walls, otherwise the colored airway walls.
MeshPtr FraxinusAirwayWalls::getFlyThroughAirwayWalls(PatientModelServicePtr patient)
{
	MeshPtr retval = isDetailEnabled() ? getCurrentDetailedAirwayWalls(patient) : MeshPtr();
	if(!retval)
	{
		retval = patient ? patient->getData<Mesh>(otAIRWAYS_ENHANCED) : MeshPtr();
	}
	return retval;
}

MeshPtr FraxinusAirwayWalls::getCurrentDetailedAirwayWalls(PatientModelServicePtr patient)
{
	MeshPtr retval;
	MeshPtr airwayWalls = patient ? patient->getData<Mesh>(otAIRWAYS_ENHANCED) : MeshPtr();
	QString fingerprint = airwayWalls ? sourceFingerprint(airwayWalls->getVtkPolyData()) : QString();
	std::map<QString, MeshPtr> meshes = airwayWalls ? patient->getDataOfType<Mesh>() : std::map<QString, MeshPtr>();
	for(std::map<QString, MeshPtr>::iterator iter = meshes.begin(); iter != meshes.end() && !retval; ++iter)
	{
		MeshPtr detailed = iter->second;
		if(detailed && detailed->getOrganType() == otAIRWAYS_ENHANCED_DETAILED && isSameSource(storedSourceFingerprint(detailed->getVtkPolyData()), fingerprint))
		{
			retval = detailed;
		}
	}
	return retval;
}

/// The same number of points and cells and colors, and the same extent to 0.05 mm: saving and loading changes the coordinates slightly
bool FraxinusAirwayWalls::isSameSource(QString fingerprint, QString other)
{
	return isSameFingerprint(fingerprint.split(" "), other.split(" "));
}

/// Identifies the airway walls a detailed mesh was made from: their size and extent
QString FraxinusAirwayWalls::sourceFingerprint(vtkPolyDataPtr airwayWalls)
{
	QStringList retval;
	if(airwayWalls)
	{
		double bounds[6];
		airwayWalls->GetBounds(bounds);
		retval << QString::number(airwayWalls->GetNumberOfPoints()) << QString::number(airwayWalls->GetNumberOfCells());
		for(double bound : bounds)
		{
			retval << QString::number(bound, 'f', 3);
		}
		retval << colorChecksum(airwayWalls); // the colors may change without other changes
	}
	return retval.join(" ");
}

// --------------------------------------------------------

DetailedAirwayWallsBuilder::DetailedAirwayWallsBuilder(PatientModelServicePtr patient, SessionStorageServicePtr session) :
	mPatient(patient),
	mSession(session),
	mCancel(new std::atomic<bool>(false))
{
	connect(mSession.get(), &SessionStorageService::sessionChanged, this, &DetailedAirwayWallsBuilder::sessionChanged);
	connect(mPatient.get(), &PatientModelService::dataAddedOrRemoved, this, &DetailedAirwayWallsBuilder::startIfMissing);
	connect(settings(), &Settings::valueChangedFor, this, &DetailedAirwayWallsBuilder::settingChanged);
	connect(&mWatcher, &QFutureWatcher<Result>::finished, this, &DetailedAirwayWallsBuilder::buildFinished);
}

/// Stops a running build after its current step
DetailedAirwayWallsBuilder::~DetailedAirwayWallsBuilder()
{
	*mCancel = true;
	mWatcher.waitForFinished();
}

/// Another patient: stop building for the previous one
void DetailedAirwayWallsBuilder::sessionChanged()
{
	*mCancel = true;
	this->startIfMissing();
}

void DetailedAirwayWallsBuilder::settingChanged(QString key)
{
	if(key == FraxinusSettingKeys::airwayWallDetail())
	{
		if(!FraxinusAirwayWalls::isDetailEnabled())
		{
			*mCancel = true; // not shown
		}
		this->startIfMissing();
	}
}

/// The airway walls with cartilage rings are missing, were made from other airway walls, or by an older version
bool DetailedAirwayWallsBuilder::isMissingOrOutdated() const
{
	MeshPtr detailed = FraxinusAirwayWalls::getCurrentDetailedAirwayWalls(mPatient);
	return !detailed || AirwayWallDetail::getVersion(detailed->getVtkPolyData()) < AirwayWallDetail::currentVersion();
}

bool DetailedAirwayWallsBuilder::Inputs::isSameAs(const Inputs& other) const
{
	MeshPtr walls = airwayWalls.lock();
	bool retval = walls && walls == other.airwayWalls.lock() && centerline.lock() == other.centerline.lock() && airwaysVolume.lock() == other.airwaysVolume.lock()
			&& similar(airwayWalls_rMd, other.airwayWalls_rMd) && FraxinusAirwayWalls::isSameSource(airwayWallsFingerprint, other.airwayWallsFingerprint);
	return retval;
}

DetailedAirwayWallsBuilder::Inputs DetailedAirwayWallsBuilder::currentInputs() const
{
	Inputs retval;
	MeshPtr airwayWalls = mPatient->getData<Mesh>(otAIRWAYS_ENHANCED);
	retval.airwayWalls = airwayWalls;
	retval.airwayWallsFingerprint = airwayWalls ? FraxinusAirwayWalls::sourceFingerprint(airwayWalls->getVtkPolyData()) : QString();
	retval.airwayWalls_rMd = airwayWalls ? airwayWalls->get_rMd() : Transform3D::Identity();
	retval.centerline = mPatient->getData<Mesh>(otCENTERLINES);
	retval.airwaysVolume = mPatient->getData<Image>(otAIRWAYS);
	return retval;
}

/// Create the airway walls with cartilage rings in a background thread, if missing or outdated, and not failed before for the same patient data
void DetailedAirwayWallsBuilder::startIfMissing()
{
	Inputs inputs = this->currentInputs();
	if(mBuilding && !inputs.isSameAs(mStarted))
	{
		*mCancel = true; // the result would be thrown away: buildFinished starts again
	}
	bool canStart = inputs.airwayWalls.lock() && inputs.centerline.lock() && !inputs.isSameAs(mFailed);
	if(!mBuilding && canStart && this->isMissingOrOutdated() && FraxinusAirwayWalls::isDetailEnabled())
	{
		this->start(inputs);
	}
}

/// The thread gets copies of the data only, no patient objects. The volume is only read, so it shares the voxels.
void DetailedAirwayWallsBuilder::start(const Inputs& inputs)
{
	MeshPtr airwayWalls = inputs.airwayWalls.lock();
	MeshPtr centerline = inputs.centerline.lock();
	vtkPolyDataPtr airwayWalls_d = vtkPolyDataPtr::New();
	airwayWalls_d->DeepCopy(airwayWalls->getVtkPolyData());
	vtkPolyDataPtr centerline_r = centerline->getTransformedPolyDataCopy(centerline->get_rMd());
	ImagePtr volume = inputs.airwaysVolume.lock();
	vtkImageDataPtr airwaysVolume;
	Transform3D volume_rMd = Transform3D::Identity();
	if(volume)
	{
		airwaysVolume = vtkImageDataPtr::New();
		airwaysVolume->ShallowCopy(volume->getBaseVtkImageData());
		volume_rMd = volume->get_rMd();
	}
	Transform3D rMd = inputs.airwayWalls_rMd;
	AirwayWallDetailParameters parameters = parametersFromSettings();
	mCancel.reset(new std::atomic<bool>(false)); // a cancelled earlier build doesn't cancel this one
	std::shared_ptr<std::atomic<bool> > cancel = mCancel;

	mStarted = inputs;
	mBuilding = true;
	mTimer.start();
	mWatcher.setFuture(QtConcurrent::run([=]() { return buildDetailedPolyData(airwayWalls_d, rMd, centerline_r, airwaysVolume, volume_rMd, parameters, cancel); }));
}

DetailedAirwayWallsBuilder::Result DetailedAirwayWallsBuilder::buildDetailedPolyData(vtkPolyDataPtr airwayWalls_d, Transform3D rMd, vtkPolyDataPtr centerline_r, vtkImageDataPtr airwaysVolume,
																					   Transform3D volume_rMd, AirwayWallDetailParameters parameters, std::shared_ptr<std::atomic<bool> > cancel)
{
	Result retval;
	try
	{
		AirwaysFromCenterline airwaysFromCenterline;
		airwaysFromCenterline.processCenterline(centerline_r);
		BranchListPtr branches = airwaysFromCenterline.getBranchList();
		if(airwaysVolume && !*cancel)
		{
			branches->setRadius(airwaysVolume, volume_rMd);
		}
		retval.polyData = AirwayWallDetail::createDetailedMesh(airwayWalls_d, rMd, branches, parameters, [cancel]() { return bool(*cancel); });
	}
	catch(std::exception& e)
	{
		retval.error = e.what();
	}
	catch(...)
	{
		retval.error = "unknown error";
	}
	return retval;
}

void DetailedAirwayWallsBuilder::buildFinished()
{
	mBuilding = false;
	Result result = mWatcher.result();
	bool cancelled = *mCancel;
	MeshPtr airwayWalls = mStarted.airwayWalls.lock();
	if(cancelled || !airwayWalls || !mStarted.isSameAs(this->currentInputs()))
	{
		this->startIfMissing(); // The patient or the airways changed or were removed while building
	}
	else if(result.polyData && result.polyData->GetNumberOfPoints() > 0)
	{
		if(this->isMissingOrOutdated())
		{
			FraxinusAirwayWalls::insertDetailedAirwayWalls(mPatient, airwayWalls, result.polyData);
			CX_LOG_INFO() << "Airway walls with cartilage rings were made in the background in " << mTimer.elapsed() << " ms";
		}
	}
	else
	{
		mFailed = mStarted;
		CX_LOG_WARNING() << "Could not make the airway walls with cartilage rings" << (result.error.isEmpty() ? QString(": empty result") : ": " + result.error)
						 << ". The airway walls without them are used.";
	}
}

} // namespace cx
