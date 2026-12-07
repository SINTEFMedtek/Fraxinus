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

#include "cxFraxinusWorkflowStatesNavigation.h"
#include <memory>
#include <QApplication>
#include <QMainWindow>
#include "cxStateService.h"
#include "cxSettings.h"
#include "cxTrackingService.h"
#include "cxTool.h"
#include "cxVideoService.h"
#include "cxPatientModelService.h"
#include "cxLogger.h"
#include "cxSessionStorageService.h"
#include "cxVisServices.h"
#include "cxClippers.h"
#include "cxInteractiveClipper.h"
#include "cxActiveData.h"
#include "cxImage.h"
#include "cxMesh.h"
#include "cxSelectDataStringPropertyBase.h"
#include "cxPointMetric.h"
#include "cxDistanceMetric.h"
#include "cxRouteToTargetFilterService.h"
#include "cxViewGroupData.h"
#include "cxProfile.h"
#include "cxDataLocations.h"
#include "cxTransferFunctions3DPresets.h"
#include "cxApplication.h"
#include "cxSyncedValue.h"
#include "cxCameraControl.h"
#include "cxFraxinusTrackingWidget.h"
#include "cxFraxinusNavigationWidget.h"
#include "cxFraxinusRegistrationWidget.h"
#include "cxFraxinusSimulatorWidget.h"
#include "cxFraxinusRobotWidget.h"
#include "cxFraxinusMDTWidget.h"
#include "cxVBCameraZoomSetting3D.h"
#include "cxProcedurePlanningWidget.h"

namespace cx
{

TrackingWorkflowState::TrackingWorkflowState(QState* parent, RegServicesPtr services) :
	FraxinusWorkflowState(parent, "FraxinusTrackingUid", "Tracking", services, true),
	m3DViewGroupNumber(0)
{}

TrackingWorkflowState::~TrackingWorkflowState()
{}

QIcon TrackingWorkflowState::getIcon() const
{
	return QIcon(":/icons/icons/tracking.svg");
}

void TrackingWorkflowState::onEntry(QEvent * event)
{
	FraxinusWorkflowState::onEntry(event);
	this->addDataToView();
}

bool TrackingWorkflowState::canEnter() const
{
	return true;
}

void TrackingWorkflowState::addDataToView()
{
	VisServicesPtr services = std::static_pointer_cast<VisServices>(mServices);

	//Assuming 3D
	ViewGroupDataPtr viewGroup0_3D = services->view()->getGroup(m3DViewGroupNumber);

	MeshPtr airwaysTubes = mServices->patient()->getData<Mesh>(otAIRWAYS_ENHANCED);
	if(airwaysTubes)
		viewGroup0_3D->addData(airwaysTubes->getUid());

	CameraControlPtr camera_control = services->view()->getCameraControl();
	if(camera_control)
	{
		ViewPtr view_3D = services->view()->get3DView(m3DViewGroupNumber);
		if(view_3D)
		{
			camera_control->setView(view_3D);
			camera_control->setAnteriorView();
			view_3D->setZoomFactor(0.5);
		}
	}
	this->setDefaultCameraStyle();
}

// --------------------------------------------------------
// --------------------------------------------------------

RegistrationWorkflowState::RegistrationWorkflowState(QState* parent, RegServicesPtr services) :
	FraxinusWorkflowState(parent, "FraxinusRegistrationUid", "Registration", services, false),
	m3DViewGroupNumber(0)
{
}

RegistrationWorkflowState::~RegistrationWorkflowState()
{}

void RegistrationWorkflowState::onEntry(QEvent * event)
{
	FraxinusWorkflowState::onEntry(event);
	this->addDataToView();

	FraxinusRegistrationWidget* fraxinusRegistrationWidget = this->getFraxinusRegistrationWidget();
	if(fraxinusRegistrationWidget)
	{
		MeshPtr tubeCenterline = mServices->patient()->getData<Mesh>(otAIRWAYS_CENTERLINES);
		if (tubeCenterline)
			fraxinusRegistrationWidget->setDefaultCenterlineMesh(tubeCenterline);
	}
}

void RegistrationWorkflowState::onExit(QEvent * event)
{
	ImagePtr ctImage = this->getCTImage();
	if(ctImage)
	{
		ctImage->setInitialWindowLevel(-1, -1);
	}
	FraxinusWorkflowState::onExit(event);
}

QIcon RegistrationWorkflowState::getIcon() const
{
	return QIcon(":/icons/icons/registration.svg");
}

FraxinusRegistrationWidget* RegistrationWorkflowState::getFraxinusRegistrationWidget()
{
	QMainWindow* mainWindow = this->getMainWindow();

	QString widgetName(FraxinusRegistrationWidget::getWidgetName());
	return mainWindow->findChild<FraxinusRegistrationWidget*>(widgetName);
}

bool RegistrationWorkflowState::canEnter() const
{
	Tool::State state = mServices->tracking()->getState();
	return (state >= Tool::tsTRACKING);
}

void RegistrationWorkflowState::addDataToView()
{
	VisServicesPtr services = std::static_pointer_cast<VisServices>(mServices);
	
	MeshPtr airwaysTubes = mServices->patient()->getData<Mesh>(otAIRWAYS_ENHANCED);
	MeshPtr airwaysTubesCenterline = mServices->patient()->getData<Mesh>(otAIRWAYS_CENTERLINES);

	//Assuming 3D ACS
	ViewGroupDataPtr viewGroup0_3D = services->view()->getGroup(m3DViewGroupNumber);

	if(airwaysTubes)
	{
		QColor color = airwaysTubes->getColor();
		double opacity = 0.3;
		color.setAlphaF(opacity);
		airwaysTubes->setColor(color);
		viewGroup0_3D->addData(airwaysTubes->getUid());
	}

	if(airwaysTubesCenterline)
		viewGroup0_3D->addData(airwaysTubesCenterline->getUid());
	
	ViewGroupDataPtr viewGroup1_2D = services->view()->getGroup(1);
	viewGroup1_2D->getGroup2DZoom()->set(0.2);
	viewGroup1_2D->getGlobal2DZoom()->set(0.2);

	ImagePtr ctImage = this->getCTImage();
	if(ctImage)
		viewGroup1_2D->addData(ctImage->getUid());

	CameraControlPtr camera_control = services->view()->getCameraControl();
	if(camera_control)
	{
		ViewPtr view_3D = services->view()->get3DView(m3DViewGroupNumber);
		camera_control->setView(view_3D);
		camera_control->setAnteriorView();
		view_3D->setZoomFactor(1.5);
	}
	this->setDefaultCameraStyle();
}

// --------------------------------------------------------
// --------------------------------------------------------

NavigationWorkflowState::NavigationWorkflowState(QState* parent, RegServicesPtr services) :
	FraxinusWorkflowState(parent, "FraxinusNavigationUid", "Navigation", services, false),
	mFlyThrough3DViewGroupNumber(2),
	mSurfaceModel3DViewGroupNumber(0)
{
	connect(mServices->session().get(), &SessionStorageService::sessionChanged, this, &NavigationWorkflowState::deleteBranchList, Qt::UniqueConnection);
}

NavigationWorkflowState::~NavigationWorkflowState()
{}

QIcon NavigationWorkflowState::getIcon() const
{
	return QIcon(":/icons/icons/navigation.svg");
}

/// The opacity buttons of the navigation widget apply to all airway walls that can be shown in the fly-through view
void NavigationWorkflowState::addAirwayWallsToOpacityControls()
{
	FraxinusNavigationWidget* fraxinusNavigationWidget = this->getFraxinusNavigationWidget();
	for(DataPtr object : this->getAirwayWallsForOpacity())
	{
		if(fraxinusNavigationWidget)
		{
			fraxinusNavigationWidget->addObjectToTubeView(object);
		}
	}
}

FraxinusNavigationWidget* NavigationWorkflowState::getFraxinusNavigationWidget()
{
	QMainWindow* mainWindow = this->getMainWindow();

	QString widgetName(FraxinusNavigationWidget::getWidgetName());
	return mainWindow->findChild<FraxinusNavigationWidget*>(widgetName);
}

void NavigationWorkflowState::onEntry(QEvent * event)
{
	//Camera styles are set below. The default camera styles would replace the fly-through camera style.
	FraxinusWorkflowState::onEntry(event, false);
	this->setupFraxinusNavigationWidget(mFlyThrough3DViewGroupNumber, mSurfaceModel3DViewGroupNumber);
	this->addDataToView();

	FraxinusNavigationWidget* fraxinusNavigationWidget = this->getFraxinusNavigationWidget();
	if(fraxinusNavigationWidget)
	{
		fraxinusNavigationWidget->setCenterline(mServices->patient()->getData<Mesh>(otAIRWAYS_CENTERLINES));
		fraxinusNavigationWidget->updateDataOnEntry();
		StructuresSelectionWidget* structureSelectionWidget = fraxinusNavigationWidget->getStructuresSelectionWidget();
		if(structureSelectionWidget)
			structureSelectionWidget->onEntry();
	}

	VisServicesPtr services = std::static_pointer_cast<VisServices>(mServices);
	CameraControlPtr camera_control = services->view()->getCameraControl();
	if(camera_control)
	{
		ViewPtr viewSurface_3D = services->view()->get3DView(mSurfaceModel3DViewGroupNumber);
		camera_control->setAnteriorView();
		if(viewSurface_3D)
		{
			viewSurface_3D->setZoomFactor(1.5);
			camera_control->setView(viewSurface_3D);
		}
	}

	QTimer::singleShot(0, this, [=](){this->setNavigationCameraStyle();});
}

void NavigationWorkflowState::setNavigationCameraStyle()
{
	this->setCameraStyleInGroup(cstDEFAULT_STYLE, mSurfaceModel3DViewGroupNumber);
	this->setCameraStyleInGroup(cstENDOSCOPE_STYLE, mFlyThrough3DViewGroupNumber);
	this->startScopeExposure(mFlyThrough3DViewGroupNumber);
}

void NavigationWorkflowState::setupFraxinusNavigationWidget(int flyThrough3DViewGroupNumber, int surfaceModel3DViewGroupNumber)
{
	std::vector<unsigned int> viewGroupNumbers;
	viewGroupNumbers.push_back(flyThrough3DViewGroupNumber);
	viewGroupNumbers.push_back(surfaceModel3DViewGroupNumber);
	FraxinusNavigationWidget* fraxinusNavigationWidget = this->getFraxinusNavigationWidget();
	if (fraxinusNavigationWidget)
	{
		StructuresSelectionWidget* structuresSelectionWidget = fraxinusNavigationWidget->getStructuresSelectionWidget();
		if(structuresSelectionWidget)
		{
			structuresSelectionWidget->setFlyThroughViewGroupNumber(flyThrough3DViewGroupNumber);
		}
		this->setupViewOptionsForStructuresSelection(structuresSelectionWidget, viewGroupNumbers);

		ImagePtr ctImage_copied = this->getCTImageCopied();
		std::vector<DataPtr> volumeViewObjects;
		volumeViewObjects.push_back(ctImage_copied);

		this->addAirwayWallsToOpacityControls();

		fraxinusNavigationWidget->setViewGroupNumber(flyThrough3DViewGroupNumber);
	}

	VisServicesPtr services = std::static_pointer_cast<VisServices>(mServices);
	if(services)
		services->view()->zoomCamera3D(flyThrough3DViewGroupNumber, VB3DCameraZoomSetting::getZoomFactor());
}


bool NavigationWorkflowState::canEnter() const
{
	Tool::State state = mServices->tracking()->getState();
	return (state >= Tool::tsTRACKING);
}

void NavigationWorkflowState::addDataToView()
{
	VisServicesPtr services = std::static_pointer_cast<VisServices>(mServices);

	ImagePtr ctImage = this->getCTImage();
	MeshPtr routeToTarget = this->getRouteToTarget();
	MeshPtr extendedRouteToTarget = this->getExtendedRouteToTarget();
	MeshPtr airways = mServices->patient()->getData<Mesh>(otAIRWAYS);
	PointMetricPtr targetPoint = this->getTargetPoint();
	MeshPtr nodules = mServices->patient()->getData<Mesh>(otNODULES);
	//DistanceMetricPtr distanceToTargetMetric = this->getDistanceToTargetMetric();


	ViewGroupDataPtr viewGroup0_3D = services->view()->getGroup(mSurfaceModel3DViewGroupNumber);
	this->setTransferfunction3D("Default", ctImage);
//	if(ctImage)
//		viewGroup0_3D->addData(ctImage->getUid());
	if(airways)
	{
		QColor c = airways->getColor();
		c.setAlphaF(0.6);
		airways->setColor(c);
		viewGroup0_3D->addData(airways->getUid());
	}
	if(targetPoint)
		viewGroup0_3D->addData(targetPoint->getUid());
	if(extendedRouteToTarget)
		viewGroup0_3D->addData(extendedRouteToTarget->getUid());
	if(routeToTarget)
		viewGroup0_3D->addData(routeToTarget->getUid());
	//if(distanceToTargetMetric)
	//	viewGroup0_3D->addData(distanceToTargetMetric->getUid());

	ViewGroupDataPtr viewGroup1_2D = services->view()->getGroup(1);
	viewGroup1_2D->getGroup2DZoom()->set(0.4);
	viewGroup1_2D->getGlobal2DZoom()->set(0.4);

	if(ctImage)
		viewGroup1_2D->addData(ctImage->getUid());
	if(targetPoint)
		viewGroup1_2D->addData(targetPoint->getUid());

	ViewGroupDataPtr viewGroup2_3D = services->view()->getGroup(mFlyThrough3DViewGroupNumber);
	//this->setTransferfunction3D("3D CT Virtual Bronchoscopy", ctImage_copied);
	if(targetPoint)
		viewGroup2_3D->addData(targetPoint->getUid());
	this->showFlyThroughAirways(mFlyThrough3DViewGroupNumber);
	if(extendedRouteToTarget)
		viewGroup2_3D->addData(extendedRouteToTarget->getUid());
	if(routeToTarget)
		viewGroup2_3D->addData(routeToTarget->getUid());
	if(nodules)
		viewGroup1_2D->addData(nodules->getUid());
}

void NavigationWorkflowState::onExit(QEvent * event)
{
	this->stopScopeExposure();
	this->hideFlyThroughAirways();
	FraxinusWorkflowState::onExit(event);
}

// --------------------------------------------------------
// --------------------------------------------------------

SimulatorWorkflowState::SimulatorWorkflowState(QState* parent, RegServicesPtr services) :
	FraxinusWorkflowState(parent, "FraxinusSimulatorUid", "Simulator", services, true),
	m3DViewGroupNumber(0)
{
}

SimulatorWorkflowState::~SimulatorWorkflowState()
{}

void SimulatorWorkflowState::onEntry(QEvent * event)
{
	FraxinusWorkflowState::onEntry(event);
	this->addDataToView();

	FraxinusTrackingWidget* fraxinusTrackingWidget = dynamic_cast<FraxinusTrackingWidget*> (this->getFraxinusWidget(FraxinusTrackingWidget::getWidgetName()));
	if(fraxinusTrackingWidget)
		fraxinusTrackingWidget->startTracking();

	FraxinusSimulatorWidget* fraxinusSimulatorWidget = this->getFraxinusSimulatorWidget();
	if(fraxinusSimulatorWidget)
	{
		fraxinusSimulatorWidget->updateLockToCenterlineButton();
		MeshPtr tubeCenterline = mServices->patient()->getData<Mesh>(otAIRWAYS_CENTERLINES);
		if (tubeCenterline)
			fraxinusSimulatorWidget->setDefaultCenterlineMesh(tubeCenterline);
	}
}

void SimulatorWorkflowState::onExit(QEvent * event)
{
	ImagePtr ctImage = this->getCTImage();
	if(ctImage)
	{
		ctImage->setInitialWindowLevel(-1, -1);
	}
	FraxinusWorkflowState::onExit(event);
}

BaseWidget* SimulatorWorkflowState::getFraxinusWidget(QString widgetName)
{
	QMainWindow* mainWindow = this->getMainWindow();
	return mainWindow->findChild<BaseWidget*>(widgetName);
}

QIcon SimulatorWorkflowState::getIcon() const
{
	return QIcon(":/icons/icons/simulator.svg");
}

FraxinusSimulatorWidget* SimulatorWorkflowState::getFraxinusSimulatorWidget()
{
	QMainWindow* mainWindow = this->getMainWindow();

	QString widgetName(FraxinusSimulatorWidget::getWidgetName());
	return mainWindow->findChild<FraxinusSimulatorWidget*>(widgetName);
}

bool SimulatorWorkflowState::canEnter() const
{
	return true;
}

void SimulatorWorkflowState::addDataToView()
{
	VisServicesPtr services = std::static_pointer_cast<VisServices>(mServices);

	MeshPtr airwaysTubes = mServices->patient()->getData<Mesh>(otAIRWAYS_ENHANCED);
	MeshPtr airwaysTubesCenterline = mServices->patient()->getData<Mesh>(otAIRWAYS_CENTERLINES);

	//Assuming 3D ACS
	ViewGroupDataPtr viewGroup0_3D = services->view()->getGroup(m3DViewGroupNumber);

	if(airwaysTubes)
	{
		QColor color = airwaysTubes->getColor();
		double opacity = 0.3;
		color.setAlphaF(opacity);
		airwaysTubes->setColor(color);
		viewGroup0_3D->addData(airwaysTubes->getUid());
	}

	if(airwaysTubesCenterline)
		viewGroup0_3D->addData(airwaysTubesCenterline->getUid());

	ViewGroupDataPtr viewGroup1_2D = services->view()->getGroup(1);
	viewGroup1_2D->getGroup2DZoom()->set(0.2);
	viewGroup1_2D->getGlobal2DZoom()->set(0.2);

	ImagePtr ctImage = this->getCTImage();
	if(ctImage)
		viewGroup1_2D->addData(ctImage->getUid());

	CameraControlPtr camera_control = services->view()->getCameraControl();
	if(camera_control)
	{
		ViewPtr view_3D = services->view()->get3DView(m3DViewGroupNumber);
		camera_control->setView(view_3D);
		camera_control->setAnteriorView();
		view_3D->setZoomFactor(1.5);
	}
	this->setDefaultCameraStyle();
}

// --------------------------------------------------------
// --------------------------------------------------------


RobotWorkflowState::RobotWorkflowState(QState* parent, RegServicesPtr services) :
	FraxinusWorkflowState(parent, "FraxinusRobotUid", "Robot", services, true),
	m3DViewGroupNumber(0)
{
}

RobotWorkflowState::~RobotWorkflowState()
{}

void RobotWorkflowState::onEntry(QEvent * event)
{
	FraxinusWorkflowState::onEntry(event);
	this->addDataToView();

	FraxinusRobotWidget* fraxinusRobotWidget = this->getFraxinusRobotWidget();
	if(fraxinusRobotWidget)
	{
		MeshPtr tubeCenterline = mServices->patient()->getData<Mesh>(otAIRWAYS_CENTERLINES);
		if (tubeCenterline)
			fraxinusRobotWidget->setDefaultCenterlineMesh(tubeCenterline);

		PointMetricPtr targetPoint = this->getTargetPoint();
		if (tubeCenterline)
			fraxinusRobotWidget->setDefaultTargetPoint(targetPoint);
	}
}

void RobotWorkflowState::onExit(QEvent * event)
{
	ImagePtr ctImage = this->getCTImage();
	if(ctImage)
	{
		ctImage->setInitialWindowLevel(-1, -1);
	}
	FraxinusWorkflowState::onExit(event);
}

BaseWidget* RobotWorkflowState::getFraxinusWidget(QString widgetName)
{
	QMainWindow* mainWindow = this->getMainWindow();
	return mainWindow->findChild<BaseWidget*>(widgetName);
}

QIcon RobotWorkflowState::getIcon() const
{
	return QIcon(":/icons/icons/robot.svg");
}

FraxinusRobotWidget* RobotWorkflowState::getFraxinusRobotWidget()
{
	QMainWindow* mainWindow = this->getMainWindow();

	QString widgetName(FraxinusRobotWidget::getWidgetName());
	return mainWindow->findChild<FraxinusRobotWidget*>(widgetName);
}

bool RobotWorkflowState::canEnter() const
{
	return true;
}

void RobotWorkflowState::addDataToView()
{
	VisServicesPtr services = std::static_pointer_cast<VisServices>(mServices);

	MeshPtr airwaysTubes = mServices->patient()->getData<Mesh>(otAIRWAYS_ENHANCED);
	MeshPtr routeToTarget = this->getRouteToTarget();
	MeshPtr extendedRouteToTarget = this->getExtendedRouteToTarget();
	PointMetricPtr targetPoint = this->getTargetPoint();

	//Assuming 3D ACS
	ViewGroupDataPtr viewGroup0_3D = services->view()->getGroup(m3DViewGroupNumber);

	if(airwaysTubes)
	{
		QColor color = airwaysTubes->getColor();
		double opacity = 0.3;
		color.setAlphaF(opacity);
		airwaysTubes->setColor(color);
		viewGroup0_3D->addData(airwaysTubes->getUid());
	}

	ViewGroupDataPtr viewGroup1_2D = services->view()->getGroup(1);
	viewGroup1_2D->getGroup2DZoom()->set(0.2);
	viewGroup1_2D->getGlobal2DZoom()->set(0.2);

	ImagePtr ctImage = this->getCTImage();
	if(ctImage)
		viewGroup1_2D->addData(ctImage->getUid());

	if(extendedRouteToTarget)
	{
		viewGroup0_3D->addData(extendedRouteToTarget->getUid());
		viewGroup1_2D->addData(extendedRouteToTarget->getUid());
	}
		if(routeToTarget)
	{
		viewGroup0_3D->addData(routeToTarget->getUid());
		viewGroup1_2D->addData(routeToTarget->getUid());
	}
	if(targetPoint)
	{
		viewGroup0_3D->addData(targetPoint->getUid());
		viewGroup1_2D->addData(targetPoint->getUid());
	}

	CameraControlPtr camera_control = services->view()->getCameraControl();
	if(camera_control)
	{
		ViewPtr view_3D = services->view()->get3DView(m3DViewGroupNumber);
		camera_control->setView(view_3D);
		camera_control->setAnteriorView();
		view_3D->setZoomFactor(1.5);
	}
	this->setDefaultCameraStyle();
}

// --------------------------------------------------------
// --------------------------------------------------------

MDTWorkflowState::MDTWorkflowState(QState* parent, RegServicesPtr services) :
	FraxinusWorkflowState(parent, "FraxinusMDTUid", "MDT", services, true),
	m3DViewGroupNumber(0),
	m2DViewGroupNumber(1)
{}

MDTWorkflowState::~MDTWorkflowState()
{}

QIcon MDTWorkflowState::getIcon() const
{
	return QIcon(":/icons/icons/MDT.svg");
}

void MDTWorkflowState::onEntry(QEvent * event)
{
	FraxinusWorkflowState::onEntry(event);
	this->addDataToView();

	std::vector<unsigned int> viewGroupNumbers;
	viewGroupNumbers.push_back(m3DViewGroupNumber);
	viewGroupNumbers.push_back(m2DViewGroupNumber);
	ProcedurePlanningWidget* procedurePlanningWidget = this->getProcedurePlanningWidget();
	if(procedurePlanningWidget)
	{
		this->setupViewOptionsForStructuresSelection(procedurePlanningWidget->getStructuresSelectionWidget(), viewGroupNumbers);
		StructuresSelectionWidget* structureSelectionWidget = procedurePlanningWidget->getStructuresSelectionWidget();
		if(structureSelectionWidget)
			structureSelectionWidget->onEntry();
	}

	viewService()->setCenterToTool2D(false);
	this->setPointPickerIn3Dview(true);
}

bool MDTWorkflowState::canEnter() const
{
	return true;
}

void MDTWorkflowState::addDataToView()
{
	VisServicesPtr services = std::static_pointer_cast<VisServices>(mServices);

	ViewGroupDataPtr viewGroup0_3D = services->view()->getGroup(m3DViewGroupNumber);
	MeshPtr airwaysTubes = mServices->patient()->getData<Mesh>(otAIRWAYS_ENHANCED);
	if(airwaysTubes)
		viewGroup0_3D->addData(airwaysTubes->getUid());


	ImagePtr ctImage = this->getCTImage();
	ViewGroupDataPtr viewGroup1_2D = viewService()->getGroup(m2DViewGroupNumber);
	viewGroup1_2D->getGroup2DZoom()->set(0.4);
	viewGroup1_2D->getGlobal2DZoom()->set(0.4);
	if(ctImage)
		viewGroup1_2D->addData(ctImage->getUid());
}

void MDTWorkflowState::onExit(QEvent * event)
{
	viewService()->setCenterToTool2D(true);
	this->setPointPickerIn3Dview(false);
	FraxinusWorkflowState::onExit(event);
}

// --------------------------------------------------------
// --------------------------------------------------------
} //namespace cx

