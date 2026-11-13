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
#include <vtkSmartPointer.h>
#include <vtkPolyData.h>
#include "cxForwardDeclarations.h"
#include "cxTransform3D.h"
#include "cxAirwayWallDetail.h"

namespace cx
{
typedef std::shared_ptr<class BranchList> BranchListPtr;

/**
 * The airway wall meshes used in the virtual bronchoscopy fly-through view:
 * the colored airway walls, and a copy with cartilage rings and membranous wall (detailed).
 */
class org_custusx_fraxinus_core_state_EXPORT FraxinusAirwayWalls
{
public:
	static QString detailSettingKey();
	static QString debugColoringSettingKey();
	static bool isDetailEnabled();
	static MeshPtr createDetailedAirwayWalls(PatientModelServicePtr patient, MeshPtr airwayWalls, BranchListPtr branches);
	static MeshPtr insertDetailedAirwayWalls(PatientModelServicePtr patient, MeshPtr airwayWalls, vtkPolyDataPtr detailedPolyData);
	static MeshPtr getFlyThroughAirwayWalls(PatientModelServicePtr patient);
};

/**
 * Creates the airway walls with cartilage rings in a background thread for patients processed before they existed,
 * after a patient is loaded or when they are enabled. The fly-through view swaps to them when they are inserted.
 */
class org_custusx_fraxinus_core_state_EXPORT DetailedAirwayWallsBuilder : public QObject
{
	Q_OBJECT
public:
	DetailedAirwayWallsBuilder(PatientModelServicePtr patient, SessionStorageServicePtr session);
	virtual ~DetailedAirwayWallsBuilder();

private slots:
	void sessionChanged();
	void settingChanged(QString key);
	void buildFinished();

private:
	void startIfMissing();
	bool isMissingOrOutdated() const;
	static vtkPolyDataPtr buildDetailedPolyData(vtkPolyDataPtr airwayWalls_d, Transform3D rMd, MeshPtr centerline, ImagePtr airwaysVolume, AirwayWallDetailParameters parameters);

	PatientModelServicePtr mPatient;
	SessionStorageServicePtr mSession;
	QFutureWatcher<vtkPolyDataPtr> mWatcher;
	QElapsedTimer mTimer;
	QString mAirwayWallsUid;
	int mSessionNumber = 0;
	int mStartedSessionNumber = -1;
};
typedef std::shared_ptr<DetailedAirwayWallsBuilder> DetailedAirwayWallsBuilderPtr;

} // namespace cx

#endif // CXFRAXINUSAIRWAYWALLS_H
