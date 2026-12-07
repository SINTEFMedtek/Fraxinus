/*=========================================================================
This file is part of CustusX, an Image Guided Therapy Application.

Copyright (c) SINTEF Department of Medical Technology.
All rights reserved.

CustusX is released under a BSD 3-Clause license.

See Lisence.txt (https://github.com/SINTEFMedtek/CustusX/blob/master/License.txt) for details.
=========================================================================*/

#ifndef CXFRAXINUSAIRWAYWALLS_H
#define CXFRAXINUSAIRWAYWALLS_H

#include "org_custusx_fraxinus_core_state_Export.h"
#include <QString>
#include <QObject>
#include <QFutureWatcher>
#include <QElapsedTimer>
#include <atomic>
#include <memory>
#include <vtkSmartPointer.h>
#include <vtkPolyData.h>
#include "cxForwardDeclarations.h"
#include "cxTransform3D.h"

namespace cx
{
typedef std::shared_ptr<class BranchList> BranchListPtr;
struct AirwayWallDetailParameters;

/**
 * The airway wall meshes used in the virtual bronchoscopy fly-through view:
 * the colored airway walls, and a copy with cartilage rings and membranous wall (detailed).
 */
class org_custusx_fraxinus_core_state_EXPORT FraxinusAirwayWalls
{
public:
	static QString debugColoringSettingKey();
	static bool isDetailEnabled();
	static MeshPtr insertDetailedAirwayWalls(PatientModelServicePtr patient, MeshPtr airwayWalls, vtkPolyDataPtr detailedPolyData);
	static MeshPtr getFlyThroughAirwayWalls(PatientModelServicePtr patient);
	/// The detailed airway walls, if they were made from the current airway walls
	static MeshPtr getCurrentDetailedAirwayWalls(PatientModelServicePtr patient);
	static QString sourceFingerprint(vtkPolyDataPtr airwayWalls);
	static bool isSameSource(QString fingerprint, QString other);
	static void removeDetailedAirwayWalls(PatientModelServicePtr patient, QString exceptUid = QString());
};

/**
 * Creates the airway walls with cartilage rings in a background thread when they are missing or outdated:
 * after the airways are processed, for patients processed before they existed, and when they are enabled.
 * The fly-through view swaps to them when they are inserted.
 */
class org_custusx_fraxinus_core_state_EXPORT DetailedAirwayWallsBuilder : public QObject
{
	Q_OBJECT
public:
	DetailedAirwayWallsBuilder(PatientModelServicePtr patient, SessionStorageServicePtr session);
	virtual ~DetailedAirwayWallsBuilder();

	/// The patient data a build is made from, to see if they changed while building. Another patient has other data objects.
	struct Inputs
	{
		std::weak_ptr<Mesh> airwayWalls;
		std::weak_ptr<Mesh> centerline;
		std::weak_ptr<Image> airwaysVolume;
		QString airwayWallsFingerprint; ///< the airway walls may get new data without a new object
		Transform3D airwayWalls_rMd = Transform3D::Identity(); ///< and may be registered again
		bool isSameAs(const Inputs& other) const; ///< false if the airway walls are gone
	};
	struct Result
	{
		vtkPolyDataPtr polyData;
		QString error;
	};

private slots:
	void settingChanged(QString key);
	void sessionChanged();
	void buildFinished();
	void startIfMissing();

private:
	bool isMissingOrOutdated() const;
	Inputs currentInputs() const;
	void start(const Inputs& inputs);
	static Result buildDetailedPolyData(vtkPolyDataPtr airwayWalls_d, Transform3D rMd, vtkPolyDataPtr centerline_r, vtkImageDataPtr airwaysVolume, Transform3D volume_rMd,
										AirwayWallDetailParameters parameters, std::shared_ptr<std::atomic<bool> > cancel);

	PatientModelServicePtr mPatient;
	SessionStorageServicePtr mSession;
	QFutureWatcher<Result> mWatcher;
	QElapsedTimer mTimer;
	Inputs mStarted;
	Inputs mFailed; ///< not tried again for the same patient data
	std::shared_ptr<std::atomic<bool> > mCancel; ///< of the running build
	bool mBuilding = false; ///< from the start until buildFinished, unlike the watcher, which stops running before its finished signal arrives
};
typedef std::shared_ptr<DetailedAirwayWallsBuilder> DetailedAirwayWallsBuilderPtr;

} // namespace cx

#endif // CXFRAXINUSAIRWAYWALLS_H
