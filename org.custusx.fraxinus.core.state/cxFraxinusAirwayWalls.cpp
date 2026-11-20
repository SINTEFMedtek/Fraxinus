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

namespace cx
{

namespace
{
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

QString FraxinusAirwayWalls::detailSettingKey()
{
	return "Fraxinus/airwayWallDetail";
}

/// Debug coloring of the detailed airway walls: none, theta, s or generation. Delete the detailed mesh to recreate it.
QString FraxinusAirwayWalls::debugColoringSettingKey()
{
	return "Fraxinus/airwayWallDebugColoring";
}

bool FraxinusAirwayWalls::isDetailEnabled()
{
	return settings()->value(detailSettingKey(), true).toBool();
}

MeshPtr FraxinusAirwayWalls::insertDetailedAirwayWalls(PatientModelServicePtr patient, MeshPtr airwayWalls, vtkPolyDataPtr detailedPolyData)
{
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
	CX_LOG_INFO() << "Created airway walls with cartilage rings: " << detailedPolyData->GetNumberOfPoints() << " points";
	return retval;
}

/// The detailed airway walls if enabled and available, otherwise the colored airway walls.
MeshPtr FraxinusAirwayWalls::getFlyThroughAirwayWalls(PatientModelServicePtr patient)
{
	MeshPtr retval = patient ? patient->getData<Mesh>(otAIRWAYS_ENHANCED_DETAILED) : MeshPtr();
	if(!retval || !isDetailEnabled())
	{
		retval = patient ? patient->getData<Mesh>(otAIRWAYS_ENHANCED) : MeshPtr();
	}
	return retval;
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

void DetailedAirwayWallsBuilder::sessionChanged()
{
	++mSessionNumber;
	this->startIfMissing();
}

void DetailedAirwayWallsBuilder::settingChanged(QString key)
{
	if(key == FraxinusAirwayWalls::detailSettingKey())
	{
		this->startIfMissing();
	}
}

/// The airway walls with cartilage rings are missing, or were made by an older version
bool DetailedAirwayWallsBuilder::isMissingOrOutdated() const
{
	MeshPtr detailed = mPatient->getData<Mesh>(otAIRWAYS_ENHANCED_DETAILED);
	return !detailed || AirwayWallDetail::getVersion(detailed->getVtkPolyData()) < AirwayWallDetail::currentVersion();
}

bool DetailedAirwayWallsBuilder::Inputs::isSameAs(const Inputs& other) const
{
	return sessionNumber == other.sessionNumber && airwayWalls.lock() == other.airwayWalls.lock() && centerline.lock() == other.centerline.lock()
			&& airwaysVolume.lock() == other.airwaysVolume.lock();
}

DetailedAirwayWallsBuilder::Inputs DetailedAirwayWallsBuilder::currentInputs() const
{
	Inputs retval;
	retval.sessionNumber = mSessionNumber;
	retval.airwayWalls = mPatient->getData<Mesh>(otAIRWAYS_ENHANCED);
	retval.centerline = mPatient->getData<Mesh>(otCENTERLINES);
	retval.airwaysVolume = mPatient->getData<Image>(otAIRWAYS);
	return retval;
}

/// Create the airway walls with cartilage rings in a background thread, if missing or outdated, and not failed before for the same patient data
void DetailedAirwayWallsBuilder::startIfMissing()
{
	Inputs inputs = this->currentInputs();
	MeshPtr airwayWalls = inputs.airwayWalls.lock();
	MeshPtr centerline = inputs.centerline.lock();
	bool failedBefore = mFailed.airwayWalls.lock() && inputs.isSameAs(mFailed);
	if(airwayWalls && centerline && this->isMissingOrOutdated() && FraxinusAirwayWalls::isDetailEnabled() && !mWatcher.isRunning() && !failedBefore)
	{
		// The thread gets copies of the data only, no patient objects
		vtkPolyDataPtr airwayWalls_d = vtkPolyDataPtr::New();
		airwayWalls_d->DeepCopy(airwayWalls->getVtkPolyData());
		vtkPolyDataPtr centerline_r = centerline->getTransformedPolyDataCopy(centerline->get_rMd());
		ImagePtr volume = inputs.airwaysVolume.lock();
		vtkImageDataPtr airwaysVolume;
		Transform3D volume_rMd = Transform3D::Identity();
		if(volume)
		{
			airwaysVolume = vtkImageDataPtr::New();
			airwaysVolume->DeepCopy(volume->getBaseVtkImageData());
			volume_rMd = volume->get_rMd();
		}
		Transform3D rMd = airwayWalls->get_rMd();
		AirwayWallDetailParameters parameters = parametersFromSettings();
		std::shared_ptr<std::atomic<bool> > cancel = mCancel;

		mStarted = inputs;
		mTimer.start();
		mWatcher.setFuture(QtConcurrent::run([=]() { return buildDetailedPolyData(airwayWalls_d, rMd, centerline_r, airwaysVolume, volume_rMd, parameters, cancel); }));
	}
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
	Result result = mWatcher.result();
	bool sameInputs = mStarted.isSameAs(this->currentInputs());
	if(*mCancel)
	{
		// Closing: nothing to do
	}
	else if(!sameInputs)
	{
		this->startIfMissing(); // The patient or the airways changed while building
	}
	else if(result.polyData && result.polyData->GetNumberOfPoints() > 0)
	{
		if(this->isMissingOrOutdated())
		{
			FraxinusAirwayWalls::insertDetailedAirwayWalls(mPatient, mStarted.airwayWalls.lock(), result.polyData);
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
