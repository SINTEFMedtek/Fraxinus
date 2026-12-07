	/*=========================================================================
This file is part of CustusX, an Image Guided Therapy Application.

Copyright (c) 2008-2014, SINTEF Department of Medical Technology
All rights reserved.

Redistribution and use in source and binary forms, with or without 
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, 
   this list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice, 
   this list of conditions and the following disclaimer in the documentation 
   and/or other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its contributors 
   may be used to endorse or promote products derived from this software 
   without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" 
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE 
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE 
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE 
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL 
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR 
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER 
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, 
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE 
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
=========================================================================*/

#ifndef CXCUSTUSXWORKFLOWSTATES_H_
#define CXCUSTUSXWORKFLOWSTATES_H_

#include "org_custusx_fraxinus_core_state_Export.h"

#include <iostream>
#include <QState>
#include <QStateMachine>
#include <QString>
#include <QAction>
#include <QDialog>
#include <QCheckBox>
#include "cxTypeConversions.h"
#include "cxRequestEnterStateTransition.h"
#include "cxWorkflowState.h"
#include <memory>
#include "cxViewService.h"
#include "cxFraxinusSegmentations.h"

class QMainWindow;

namespace cx
{
typedef std::shared_ptr<class StateServiceBackend> StateServiceBackendPtr;
typedef std::shared_ptr<class TransferFunctions3DPresets> TransferFunctions3DPresetsPtr;
typedef std::shared_ptr<class FraxinusSegmentations> FraxinusSegmentationsPtr;
typedef std::shared_ptr<class RouteGuidanceRep> RouteGuidanceRepPtr;
typedef std::shared_ptr<class ScopeExposureController> ScopeExposureControllerPtr;
typedef std::weak_ptr<class View> ViewWeakPtr;
class NewLoadPatientWidget;
class FraxinusVBWidget;
class PinpointWidget;
class StructuresSelectionWidget;
class TumorInformationWidget;
class ProcedurePlanningWidget;
class ImportWorkflowState;

#define MAX_GENERATION_FOR_AUTOMATIC_CAMERA_ROTATION 3


class org_custusx_fraxinus_core_state_EXPORT FraxinusWorkflowState : public WorkflowState
{
	Q_OBJECT
public:
	FraxinusWorkflowState(QState* parent, QString uid, QString name, RegServicesPtr services, bool enableAction = true);
	virtual void setCameraStyleInGroup(CAMERA_STYLE_TYPE style, int groupIdx);
	virtual void onEntry(QEvent* event, bool setCamera = true);
	virtual void onExit(QEvent* event) override;

	ImagePtr getCTImage() const;

protected:
	bool mEntered = false; ///< from onEntry to onExit. Not QState::active(), which is set only after entered() is handled
	ViewServicePtr viewService();
	MeshPtr getRouteToTarget() const;
	MeshPtr getExtendedRouteToTarget() const;
	QMainWindow *getMainWindow();
	NewLoadPatientWidget *getNewLoadPatientWidget();
	FraxinusVBWidget *getVBWidget();
	ProcedurePlanningWidget *getProcedurePlanningWidget();
	PinpointWidget *getPinpointWidget();
	ImagePtr getCTImageCopied() const;
	ImagePtr createCopiedImage(ImagePtr originalImage) const;
	ImagePtr copyAndResampleImageTo512x512(ImagePtr inputImage) const;
	PointMetricPtr getPointMetric(QString pointMetricName) const;
	PointMetricPtr	getTargetPoint() const;
	PointMetricPtr	getEndoscopePoint() const;
	DistanceMetricPtr getDistanceToTargetMetric() const;
	void createRouteToTarget(bool makeRouteInformationFile);
	void addRadiusToAirwayCenterlineIfMissing();
	void setMeshOpacity(MeshPtr mesh, double opacity);

	BranchListPtr mBranchList;
	std::vector< Eigen::Vector3d > mRouteToTargetPositions;
	std::vector< double > mRouteToTargetCameraRotations;
	std::vector< int > mRouteToTargetGenerationNumbers;
	std::vector< double > mRouteToTargetRadius;

	bool mUpdateFocus = false;
	RouteGuidanceRepPtr mRouteGuidanceRep;
	ViewWeakPtr mRouteGuidanceView;
	int mRouteGuidanceViewGroupNumber = -1;
	ScopeExposureControllerPtr mScopeExposureController;
	int mFlyThroughAirwaysViewGroupNumber = -1;
	std::weak_ptr<Mesh> mFlyThroughAirways;


	void setTransferfunction3D(QString transferfunction, ImagePtr image);
	void setTransferfunction2D(QString transferfunction, ImagePtr image);
	void setPointPickerIn3Dview(bool active);
	void setRTTInVBWidget();
	void setupViewOptionsInVBWidget(int flyThrough3DViewGroupNumber, int surfaceModel3DViewGroupNumber, int m2DViewGroupNumber);
	void setupViewOptionsForStructuresSelection(StructuresSelectionWidget *widget, std::vector<unsigned int> viewGroupNumbers);
	void setupTumorInformationWidget(TumorInformationWidget *widget, std::vector<unsigned int> viewGroupNumbers);
	void setupVBWidget(int flyThrough3DViewGroupNumber, int surfaceModel3DViewGroupNumber, int m2DViewGroupNumber);
	void createBranchList();
	void deleteBranchList();
	void cleanupVBWidget();
	void showRouteGuidance(int flyThrough3DViewGroupNumber);
	void hideRouteGuidance();
	void showFlyThroughAirways(int flyThrough3DViewGroupNumber);
	void hideFlyThroughAirways();
	std::vector<DataPtr> getAirwayWallsForOpacity() const;
	virtual void addAirwayWallsToOpacityControls();
	void startScopeExposure(int flyThrough3DViewGroupNumber);
	void stopScopeExposure();
	void setupPinPointWidget(std::vector<unsigned int> viewGroupNumbers);
	void setupProcedurePlanningWidget(std::vector<unsigned int> viewGroupNumbers);

	InteractiveClipperPtr enableInvertedClipper(QString clipper_name, bool on);
	void removeAllDataFromClipper(InteractiveClipperPtr clipper);
	void setCamera(int viewGroupNr);

	virtual void addDataToView() = 0;

protected slots:
	void addRouteGuidanceToView();
	void airwayWallDetailSettingChanged(QString key);
	void updateFlyThroughAirways();
	virtual void setDefaultCameraStyle();
	virtual void setVBFlythroughCameraStyle(int flyThrough3DViewGroupNumber, int surfaceModel3DViewGroupNumber, int m2DViewGroupNumber);
	virtual void setVBCutplanesCameraStyle(int flyThrough3DViewGroupNumber, int surfaceModel3DViewGroupNumber, int m2DViewGroupNumber);
	virtual void setAnyplaneCameraStyle(int flyThrough3DViewGroupNumber, int surfaceModel3DViewGroupNumber, int m2DViewGroupNumber);
	void updateFocus();

signals:
	void routeToTargetCreated();

private:
	void onEntryDefault(QEvent *event, bool setCamera = true);
	ImagePtr getActiveImage();
	TransferFunctions3DPresetsPtr getTransferfunctionPresets();
};


class org_custusx_fraxinus_core_state_EXPORT PatientWorkflowState: public FraxinusWorkflowState
{
Q_OBJECT

public:
	PatientWorkflowState(QState* parent, RegServicesPtr services);
	virtual ~PatientWorkflowState();
	virtual QIcon getIcon() const;
	virtual bool canEnter() const;
	virtual void onEntry(QEvent* event);
	virtual void onExit(QEvent * event);

signals:
	void goToPinpointWorkflow();
	void segmentationFinished();

public:
	void setImportWorkflowState(ImportWorkflowState* state);

private slots:
	void onExistingPatientLoaded();
	void runSegmentation();

private:
	virtual void addDataToView();
	NewLoadPatientWidget* mNewLoadPatientWidget;
	FraxinusSegmentationsPtr mFraxinusSegmentations;
	RegServicesPtr mRegServices;
	ImportWorkflowState* mImportWorkflowState = nullptr;
};

class org_custusx_fraxinus_core_state_EXPORT ImportWorkflowState: public FraxinusWorkflowState
{
Q_OBJECT

public:
	ImportWorkflowState(QState* parent, RegServicesPtr services);
	virtual ~ImportWorkflowState();
	virtual QIcon getIcon() const;
	virtual bool canEnter() const;
	virtual void onEntry(QEvent *event);
	virtual void onExit(QEvent * event);
	virtual void enableAction(bool enable) override;

private:
	virtual void addDataToView();
};

class org_custusx_fraxinus_core_state_EXPORT ProcessWorkflowState: public FraxinusWorkflowState
{
Q_OBJECT

public:
	ProcessWorkflowState(QState* parent, RegServicesPtr services);
	virtual ~ProcessWorkflowState();
	virtual QIcon getIcon() const;
	virtual void onEntry(QEvent* event);
	void onExit(QEvent *event);
	virtual bool canEnter() const;
	virtual void enableAction(bool enable) override;
signals:
  void segmentationFinished();
private slots:
	void segmentationFinishedSlot();
private:
	virtual void addDataToView();

	FraxinusSegmentationsPtr mFraxinusSegmentations;
};

class org_custusx_fraxinus_core_state_EXPORT PinpointWorkflowState: public FraxinusWorkflowState
{
Q_OBJECT

public:
	PinpointWorkflowState(QState* parent, RegServicesPtr services);
	virtual ~PinpointWorkflowState();
	virtual QIcon getIcon() const;
	virtual void onEntry(QEvent *event);
	void onExit(QEvent *event);
	virtual bool canEnter() const;
signals:
	void targetMetricSet();
private slots:
	void onPatientChanged();
	void dataAddedOrRemovedSlot();
	void createRoute();
	void pointChanged();
	void updateTargetPoint();
	void showViaPoints(bool show);

private:
	void addDataToView();
	void setManualToolToTargetPosition();
	void showRouteToTarget();
	void deleteOldRouteToTarget();
	void setLungWindow();
	void setAbdomenWindow();
	void showTargetPoint(bool show);
	void showPointMetric(PointMetricPtr point, bool show);

	bool mPointChanged;
	bool mUpdateTargetAllowed = true;
	unsigned int m3DViewGroupNumber;
	unsigned int m2DViewGroupNumber;
};

class org_custusx_fraxinus_core_state_EXPORT VirtualBronchoscopyFlyThroughWorkflowState: public FraxinusWorkflowState
{
Q_OBJECT

public:
	VirtualBronchoscopyFlyThroughWorkflowState(QState* parent, RegServicesPtr services);
	virtual ~VirtualBronchoscopyFlyThroughWorkflowState();
	virtual QIcon getIcon() const;
	virtual void onEntry(QEvent* event);
	void onExit(QEvent *event);
	virtual bool canEnter() const;
private:
	void addDataToView();
	unsigned int mFlyThrough3DViewGroupNumber;
	unsigned int mSurfaceModel3DViewGroupNumber;
	unsigned int m2DViewGroupNumber;
};

class org_custusx_fraxinus_core_state_EXPORT VirtualBronchoscopyCutPlanesWorkflowState: public FraxinusWorkflowState
{
Q_OBJECT

public:
	VirtualBronchoscopyCutPlanesWorkflowState(QState* parent, RegServicesPtr services);
	virtual ~VirtualBronchoscopyCutPlanesWorkflowState();
	virtual QIcon getIcon() const;
	virtual void onEntry(QEvent* event);
	void onExit(QEvent *event);
	virtual bool canEnter() const;

private:
	void addDataToView();
	unsigned int mFlyThrough3DViewGroupNumber;
	unsigned int mSurfaceModel3DViewGroupNumber;
	unsigned int m2DViewGroupNumber;
};

class org_custusx_fraxinus_core_state_EXPORT VirtualBronchoscopyAnyplaneWorkflowState: public FraxinusWorkflowState
{
Q_OBJECT

public:
	VirtualBronchoscopyAnyplaneWorkflowState(QState* parent, RegServicesPtr services);
	virtual ~VirtualBronchoscopyAnyplaneWorkflowState();
	virtual QIcon getIcon() const;
	virtual void onEntry(QEvent* event);
	void onExit(QEvent *event);
	virtual bool canEnter() const;
private:
	void addDataToView();
	unsigned int mFlyThrough3DViewGroupNumber;
	unsigned int mSurfaceModel3DViewGroupNumber;
	unsigned int m2DViewGroupNumber;
	unsigned int m2DViewGroupNumber_2;
};

class org_custusx_fraxinus_core_state_EXPORT ProcedurePlanningWorkflowState: public FraxinusWorkflowState
{
Q_OBJECT

public:
	ProcedurePlanningWorkflowState(QState* parent, RegServicesPtr services);
	virtual ~ProcedurePlanningWorkflowState();
	virtual QIcon getIcon() const;
	virtual void onEntry(QEvent* event);
	void onExit(QEvent *event);
	virtual bool canEnter() const;

private:
	void addDataToView();
	unsigned int m3DViewGroupNumber;
	unsigned int m2DViewGroupNumber;
};

/**
 * @}
 */
}
#endif /* CXCUSTUSXWORKFLOWSTATES_H_ */
