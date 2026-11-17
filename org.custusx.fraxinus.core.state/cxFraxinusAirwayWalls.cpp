/*=========================================================================
This file is part of CustusX, an Image Guided Therapy Application.

Copyright (c) SINTEF Department of Medical Technology.
All rights reserved.

CustusX is released under a BSD 3-Clause license.

See Lisence.txt (https://github.com/SINTEFMedtek/CustusX/blob/master/License.txt) for details.
=========================================================================*/

#include "cxFraxinusAirwayWalls.h"
#include <vtkPolyData.h>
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

/// Create, insert and save the airway walls with cartilage rings and membranous wall, from the colored airway walls.
MeshPtr FraxinusAirwayWalls::createDetailedAirwayWalls(PatientModelServicePtr patient, MeshPtr airwayWalls, BranchListPtr branches)
{
	MeshPtr retval;
	if(patient && airwayWalls && branches)
	{
		vtkPolyDataPtr polyData = AirwayWallDetail::createDetailedMesh(airwayWalls->getVtkPolyData(), airwayWalls->get_rMd(), branches, parametersFromSettings());
		retval = insertDetailedAirwayWalls(patient, airwayWalls, polyData);
	}
	return retval;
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
	mSession(session)
{
	connect(mSession.get(), &SessionStorageService::sessionChanged, this, &DetailedAirwayWallsBuilder::sessionChanged);
	connect(settings(), &Settings::valueChangedFor, this, &DetailedAirwayWallsBuilder::settingChanged);
	connect(&mWatcher, &QFutureWatcher<vtkPolyDataPtr>::finished, this, &DetailedAirwayWallsBuilder::buildFinished);
}

DetailedAirwayWallsBuilder::~DetailedAirwayWallsBuilder()
{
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

/// Patients processed before the current airway walls with cartilage rings: Create them in a background thread.
void DetailedAirwayWallsBuilder::startIfMissing()
{
	MeshPtr airwayWalls = mPatient->getData<Mesh>(otAIRWAYS_ENHANCED);
	MeshPtr centerline = mPatient->getData<Mesh>(otCENTERLINES);
	if(airwayWalls && centerline && this->isMissingOrOutdated() && FraxinusAirwayWalls::isDetailEnabled() && !mWatcher.isRunning())
	{
		// The thread works on copies, except the airway volume, which is only read
		vtkPolyDataPtr airwayWalls_d = vtkPolyDataPtr::New();
		airwayWalls_d->DeepCopy(airwayWalls->getVtkPolyData());
		vtkPolyDataPtr centerline_d = vtkPolyDataPtr::New();
		centerline_d->DeepCopy(centerline->getVtkPolyData());
		MeshPtr centerlineCopy(new Mesh(centerline->getUid(), centerline->getName(), centerline_d));
		centerlineCopy->get_rMd_History()->setRegistration(centerline->get_rMd());
		ImagePtr airwaysVolume = mPatient->getData<Image>(otAIRWAYS);
		Transform3D rMd = airwayWalls->get_rMd();
		AirwayWallDetailParameters parameters = parametersFromSettings();

		mAirwayWallsUid = airwayWalls->getUid();
		mStartedSessionNumber = mSessionNumber;
		mTimer.start();
		mWatcher.setFuture(QtConcurrent::run([=]() { return buildDetailedPolyData(airwayWalls_d, rMd, centerlineCopy, airwaysVolume, parameters); }));
	}
}

vtkPolyDataPtr DetailedAirwayWallsBuilder::buildDetailedPolyData(vtkPolyDataPtr airwayWalls_d, Transform3D rMd, MeshPtr centerline, ImagePtr airwaysVolume, AirwayWallDetailParameters parameters)
{
	AirwaysFromCenterline airwaysFromCenterline;
	airwaysFromCenterline.processCenterline(centerline);
	BranchListPtr branches = airwaysFromCenterline.getBranchList();
	if(airwaysVolume)
	{
		branches->setRadius(airwaysVolume);
	}
	return AirwayWallDetail::createDetailedMesh(airwayWalls_d, rMd, branches, parameters);
}

void DetailedAirwayWallsBuilder::buildFinished()
{
	MeshPtr airwayWalls = mPatient->getData<Mesh>(otAIRWAYS_ENHANCED);
	bool samePatient = (mStartedSessionNumber == mSessionNumber) && airwayWalls && (airwayWalls->getUid() == mAirwayWallsUid);
	vtkPolyDataPtr polyData = mWatcher.result();
	if(samePatient && this->isMissingOrOutdated() && polyData && polyData->GetNumberOfPoints() > 0)
	{
		FraxinusAirwayWalls::insertDetailedAirwayWalls(mPatient, airwayWalls, polyData);
		CX_LOG_INFO() << "Airway walls with cartilage rings were made in the background in " << mTimer.elapsed() << " ms";
	}
	else
	{
		this->startIfMissing(); // The patient changed while building
	}
}

} // namespace cx
