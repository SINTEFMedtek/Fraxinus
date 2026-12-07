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

#include "cxFraxinusWorkflowStates.h"
#include <memory>
#include <QApplication>
#include <QMainWindow>
#include <vtkPolyData.h>
#include <vtkPointData.h>
#include <vtkImageData.h>
#include "cxStateService.h"
#include "cxSettings.h"
#include "cxTrackingService.h"
#include "cxTool.h"
#include "cxVideoService.h"
#include "cxPatientModelService.h"
#include "cxLogger.h"
#include "cxRegServices.h"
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
#include <vtkCamera.h>
#include "cxVBCameraZoomSetting3D.h"
#include "cxPinpointWidget.h"
#include "cxFraxinusVBWidget.h"
#include "cxProcedurePlanningWidget.h"
#include "cxFraxinusSegmentations.h"
#include "cxBranchList.h"
#include "cxRouteToTarget.h"
#include "cxAirwaysFromCenterline.h"
#include "cxNewLoadPatientWidget.h"
#include "cxImageAlgorithms.h"
#include "cxRouteGuidanceRep.h"
#include "cxScopeExposure.h"
#include "cxFraxinusAirwayWalls.h"
#include "cxFraxinusSettingKeys.h"
#include "cxView.h"
#include <QGroupBox>
#include <QTimer>

namespace cx
{

FraxinusWorkflowState::FraxinusWorkflowState(QState* parent, QString uid, QString name, RegServicesPtr services, bool enableAction) :
	WorkflowState(parent, uid, name, services, enableAction)
{
	connect(mServices->patient().get(), &PatientModelService::patientChanged, this, &FraxinusWorkflowState::canEnterSlot);
}

ViewServicePtr FraxinusWorkflowState::viewService()
{
	VisServicesPtr services = std::static_pointer_cast<VisServices>(mServices);
	if(services)
		return services->view();
	else
	{
		CX_LOG_WARNING() << "FraxinusWorkflowState::viewService(): Got no VisServices";
		return ViewServicePtr();
	}
}

void FraxinusWorkflowState::setCameraStyleInGroup(CAMERA_STYLE_TYPE style, int groupIdx)
{
	if(viewService())
		viewService()->setCameraStyle(style, groupIdx);
}

InteractiveClipperPtr FraxinusWorkflowState::enableInvertedClipper(QString clipper_name, bool on)
{
	InteractiveClipperPtr anyplaneClipper;
	if(viewService())
	{
		ClippersPtr clippers = viewService()->getClippers();
		anyplaneClipper = clippers->getClipper(clipper_name);
		anyplaneClipper->useClipper(on);
		anyplaneClipper->invertPlane(true);
	}
	
	return anyplaneClipper;
}

void FraxinusWorkflowState::removeAllDataFromClipper(InteractiveClipperPtr clipper)
{
	std::map<QString, DataPtr> datas = clipper->getDatas();
	std::map<QString, DataPtr>::iterator it = datas.begin();
	for(; it != datas.end(); ++it)
	{
		clipper->removeData(it->second);
	}
}

void FraxinusWorkflowState::setPointPickerIn3Dview(bool active)
{
	int viewGroupNumber3D = 0;
	ViewGroupData::Options options = viewService()->getGroup(viewGroupNumber3D)->getOptions();
	options.mShowPointPickerProbe = active;
	viewService()->getGroup(viewGroupNumber3D)->setOptions(options);
}

ImagePtr FraxinusWorkflowState::getActiveImage()
{
	ActiveDataPtr activeData = mServices->patient()->getActiveData();
	if(!activeData)
		return ImagePtr();
	
	ImagePtr activeImage = activeData->getActive<Image>();
	return activeImage;
}

void FraxinusWorkflowState::onExit(QEvent* event)
{
	mEntered = false;
	WorkflowState::onExit(event);
}

void FraxinusWorkflowState::onEntryDefault(QEvent * event, bool setCamera)
{
	mEntered = true;
	WorkflowState::onEntry(event);
	this->enableAction(true);
	
	//Reset clipping
	InteractiveClipperPtr anyplaneClipper = this->enableInvertedClipper("Any", false);
	this->removeAllDataFromClipper(anyplaneClipper);
	
	//Reset viewgroups
	for(int i=0; i<3; ++i)
	{
		ViewGroupDataPtr viewgroup = viewService()->getGroup(i);
		//Clear
		viewgroup->clearData();
		
		//Set default zoomfactor
		viewgroup->getGroup2DZoom()->set(0.3);
		viewgroup->getGlobal2DZoom()->set(0.3);
	}

	//Hack to make sure camera style is set correctly
	//This is needed as set camera style needs the views to be shown before trying to set style
	if(setCamera)
		QTimer::singleShot(200, this, SLOT(setDefaultCameraStyle()));
}

void FraxinusWorkflowState::setDefaultCameraStyle()
{
	//End with view group 0, as this is usually the preferred one
	for(int i = 2; i >= 0; --i)
	{
		this->setCameraStyleInGroup(cstDEFAULT_STYLE, i);
		this->setCamera(i);
	}
}

void FraxinusWorkflowState::setVBFlythroughCameraStyle(int flyThrough3DViewGroupNumber, int surfaceModel3DViewGroupNumber, int m2DViewGroupNumber)
{
	if(mEntered) // Called from a timer, which may come after the workflow step is left
	{
		this->setCamera(surfaceModel3DViewGroupNumber);
		this->setCamera(flyThrough3DViewGroupNumber);
		this->setupVBWidget(flyThrough3DViewGroupNumber, surfaceModel3DViewGroupNumber, m2DViewGroupNumber);

		this->setCameraStyleInGroup(cstANGLED_TOOL_STYLE, surfaceModel3DViewGroupNumber);
		this->setCameraStyleInGroup(cstENDOSCOPE_STYLE, flyThrough3DViewGroupNumber);
	}
}

void FraxinusWorkflowState::setVBCutplanesCameraStyle(int flyThrough3DViewGroupNumber, int surfaceModel3DViewGroupNumber, int m2DViewGroupNumber)
{
	if(mEntered) // Called from a timer, which may come after the workflow step is left
	{
		this->setCamera(surfaceModel3DViewGroupNumber);
		this->setCamera(flyThrough3DViewGroupNumber);
		this->setupVBWidget(flyThrough3DViewGroupNumber, surfaceModel3DViewGroupNumber, m2DViewGroupNumber);

		this->setCameraStyleInGroup(cstANGLED_TOOL_STYLE, surfaceModel3DViewGroupNumber);
		this->setCameraStyleInGroup(cstENDOSCOPE_STYLE, flyThrough3DViewGroupNumber);
	}
}

void FraxinusWorkflowState::setAnyplaneCameraStyle(int flyThrough3DViewGroupNumber, int surfaceModel3DViewGroupNumber, int m2DViewGroupNumber)
{
	if(mEntered) // Called from a timer, which may come after the workflow step is left
	{
		this->setCamera(surfaceModel3DViewGroupNumber);
		this->setCamera(flyThrough3DViewGroupNumber);
		this->setupVBWidget(flyThrough3DViewGroupNumber, surfaceModel3DViewGroupNumber, m2DViewGroupNumber);

		this->setCameraStyleInGroup(cstDEFAULT_STYLE, surfaceModel3DViewGroupNumber);
		this->setCameraStyleInGroup(cstENDOSCOPE_STYLE, flyThrough3DViewGroupNumber);
	}
}

void FraxinusWorkflowState::setCamera(int viewGroupNr)
{
	CameraControlPtr camera_control = viewService()->getCameraControl();
	if(camera_control)
	{
		ViewPtr viewSurface_3D = viewService()->get3DView(viewGroupNr);
		camera_control->setView(viewSurface_3D);
		camera_control->setAnteriorView();
	}
}

void FraxinusWorkflowState::onEntry(QEvent * event, bool setCamera)
{
	this->onEntryDefault(event, setCamera);
}

MeshPtr FraxinusWorkflowState::getRouteToTarget() const
{
	QStringList allRoutes;
	std::map<QString, MeshPtr> datas = mServices->patient()->getDataOfType<Mesh>();
	
	for (std::map<QString, MeshPtr>::const_iterator iter = datas.begin(); iter != datas.end(); ++iter)
	{
		if(this->getTargetPoint())
			if(iter->first.contains(this->getTargetPoint()->getName()) && iter->first.contains(RouteToTargetFilter::getNameSuffix()) && !iter->first.contains(RouteToTargetFilter::getNameSuffixExtension()))
				return iter->second;
	}
	
	return MeshPtr();
}

MeshPtr FraxinusWorkflowState::getExtendedRouteToTarget() const
{
	QStringList allRoutes;
	std::map<QString, MeshPtr> datas = mServices->patient()->getDataOfType<Mesh>();
	
	for (std::map<QString, MeshPtr>::const_iterator iter = datas.begin(); iter != datas.end(); ++iter)
	{
		if(this->getTargetPoint())
			if(iter->first.contains(this->getTargetPoint()->getName()) && iter->first.contains(RouteToTargetFilter::getNameSuffix()) && iter->first.contains(RouteToTargetFilter::getNameSuffixExtension()))
				return iter->second;
	}
	
	return MeshPtr();
}

ImagePtr FraxinusWorkflowState::getCTImage() const
{
	return mServices->patient()->getImage(imCT, istTHORAX_CT);
}

ImagePtr FraxinusWorkflowState::getCTImageCopied() const
{
	ImagePtr imageCopied = mServices->patient()->getImage(imCT, istCOPY);

	if(imageCopied)
		return imageCopied;
	else
	{
		ImagePtr imageOriginal = mServices->patient()->getImage(imCT, istTHORAX_CT);
		if(imageOriginal)
			return createCopiedImage(imageOriginal);
	}

	return ImagePtr();
}

ImagePtr FraxinusWorkflowState::createCopiedImage(ImagePtr originalImage) const
{
	if(!originalImage)
		return originalImage;

	ImagePtr imageCopied = copyAndResampleImageTo512x512(originalImage);
	imageCopied->setImageType(istCOPY);
	mServices->patient()->insertData(imageCopied);

	return imageCopied;
}

ImagePtr FraxinusWorkflowState::copyAndResampleImageTo512x512(ImagePtr inputImage) const
{
	return resampleImageToMaxInPlaneResolution(mServices->patient(), inputImage, 512,
												inputImage->getUid()+"_copy", inputImage->getName()+"_copy");
}



PointMetricPtr FraxinusWorkflowState::getPointMetric(QString pointMetricName) const
{
	std::map<QString, PointMetricPtr> metrics = mServices->patient()->getDataOfType<PointMetric>();
	std::map<QString, PointMetricPtr>::iterator it = metrics.begin();
	PointMetricPtr metric;
	for( ; it != metrics.end(); ++it)
	{
		if(it->first.contains(pointMetricName))
		{
			metric = it->second;
			break;
		}
	}
	return metric;
}

PointMetricPtr FraxinusWorkflowState::getTargetPoint() const
{
	return getPointMetric(PinpointWidget::getTargetMetricUid());
}

PointMetricPtr FraxinusWorkflowState::getEndoscopePoint() const
{
	return getPointMetric(PinpointWidget::getEndoscopeMetricUid());
}

DistanceMetricPtr FraxinusWorkflowState::getDistanceToTargetMetric() const
{
	std::map<QString, DistanceMetricPtr> metrics = mServices->patient()->getDataOfType<DistanceMetric>();
	std::map<QString, DistanceMetricPtr>::iterator it = metrics.begin();
	DistanceMetricPtr metric;
	for( ; it != metrics.end(); ++it)
	{
		if(it->first.contains(PinpointWidget::getDistanceMetricUid()))
		{
			metric = it->second;
			break;
		}
	}
	
	return metric;
}

QMainWindow* FraxinusWorkflowState::getMainWindow()
{
	QWidgetList widgets = qApp->topLevelWidgets();
	for (QWidgetList::iterator i = widgets.begin(); i != widgets.end(); ++i)
		if ((*i)->objectName() == "main_window")
			return (QMainWindow*) (*i);
	return nullptr;
}

NewLoadPatientWidget* FraxinusWorkflowState::getNewLoadPatientWidget()
{
	QMainWindow* mainWindow = this->getMainWindow();

	QString widgetName(NewLoadPatientWidget::getWidgetName());
	return mainWindow->findChild<NewLoadPatientWidget*>(widgetName);
}

FraxinusVBWidget* FraxinusWorkflowState::getVBWidget()
{
	QMainWindow* mainWindow = this->getMainWindow();
	
	FraxinusVBWidget* widget = nullptr;
	if(mainWindow)
	{
		QString widgetName(FraxinusVBWidget::getWidgetName());
		widget = mainWindow->findChild<FraxinusVBWidget*>(widgetName);
	}
	return widget;
}

ProcedurePlanningWidget* FraxinusWorkflowState::getProcedurePlanningWidget()
{
	QMainWindow* mainWindow = this->getMainWindow();
	
	QString widgetName(ProcedurePlanningWidget::getWidgetName());
	return mainWindow->findChild<ProcedurePlanningWidget*>(widgetName);
}

PinpointWidget* FraxinusWorkflowState::getPinpointWidget()
{
	QMainWindow* mainWindow = this->getMainWindow();
	
	QString widgetName("pinpoint_widget");
	PinpointWidget* ret = mainWindow->findChild<PinpointWidget*>(widgetName);
	return ret;
}

TransferFunctions3DPresetsPtr FraxinusWorkflowState::getTransferfunctionPresets()
{
	XmlOptionFile preset(DataLocations::findConfigFilePath("presets.xml", "/transferFunctions"));
	XmlOptionFile custom = profile()->getXmlSettings().descend("presetTransferFunctions");
	TransferFunctions3DPresetsPtr transferFunctionPresets = TransferFunctions3DPresetsPtr(new TransferFunctions3DPresets(preset, custom));
	
	return transferFunctionPresets;
}

void FraxinusWorkflowState::setTransferfunction3D(QString transferfunction, ImagePtr image)
{
	if(!image)
		return;
	TransferFunctions3DPresetsPtr transferFunctionPresets = getTransferfunctionPresets();
	transferFunctionPresets->load3D(transferfunction, image);
}

void FraxinusWorkflowState::setTransferfunction2D(QString transferfunction, ImagePtr image)
{
	TransferFunctions3DPresetsPtr transferFunctionPresets = getTransferfunctionPresets();
	transferFunctionPresets->load2D(transferfunction, image);
}

void FraxinusWorkflowState::setRTTInVBWidget()
{
	FraxinusVBWidget* widget = this->getVBWidget();
	
	if(widget)
	{
		this->createRouteToTarget(false);
		widget->setRoutePositions(mRouteToTargetPositions);
		widget->setCameraRotationAlongRoute(mRouteToTargetCameraRotations);
		widget->setGenerationNumbersAlongRoute(mRouteToTargetGenerationNumbers);
		widget->setRadiusAlongRoute(mRouteToTargetRadius);
		
		MeshPtr routeToTarget = this->getRouteToTarget();
		if(routeToTarget)
			widget->setRouteToTarget(routeToTarget->getUid());
	}
}

void FraxinusWorkflowState::setupViewOptionsInVBWidget(int flyThrough3DViewGroupNumber, int surfaceModel3DViewGroupNumber, int m2DViewGroupNumber)
{
	ImagePtr ctImage_copied = this->getCTImageCopied();
	std::vector<DataPtr> volumeViewObjects;
	volumeViewObjects.push_back(ctImage_copied);
	
	FraxinusVBWidget* VBWidget = this->getVBWidget();
	if (!VBWidget)
		return;
	
	this->addAirwayWallsToOpacityControls();

	std::vector<unsigned int> viewGroupNumbers;
	viewGroupNumbers.push_back(flyThrough3DViewGroupNumber);
	if (surfaceModel3DViewGroupNumber >= 0)
		viewGroupNumbers.push_back(surfaceModel3DViewGroupNumber);
	viewGroupNumbers.push_back(m2DViewGroupNumber);
	StructuresSelectionWidget* structuresSelectionWidget = VBWidget->getStructuresSelectionWidget();
	if(structuresSelectionWidget)
		structuresSelectionWidget->setFlyThroughViewGroupNumber(flyThrough3DViewGroupNumber);
	this->setupViewOptionsForStructuresSelection(structuresSelectionWidget, viewGroupNumbers);
	
	VBWidget->setViewGroupNumber(flyThrough3DViewGroupNumber);
	
}

void FraxinusWorkflowState::setupViewOptionsForStructuresSelection(StructuresSelectionWidget* widget, std::vector<unsigned int> viewGroupNumbers)
{
	if(!widget)
	{
		return;
	}
	widget->resetButtons();

	std::vector<DataPtr> lungObjects;
	MeshPtr lungs = mServices->patient()->getData<Mesh>(otLUNGS);
	if(lungs)
		lungObjects.push_back(lungs);

	std::vector<DataPtr> lobeObjects;
	MeshPtr lobeLUL = mServices->patient()->getData<Mesh>(otLOBE_LUL);
	if(lobeLUL)
		lobeObjects.push_back(lobeLUL);
	MeshPtr lobeLLL = mServices->patient()->getData<Mesh>(otLOBE_LLL);
	if(lobeLLL)
		lobeObjects.push_back(lobeLLL);
	MeshPtr lobeRUL = mServices->patient()->getData<Mesh>(otLOBE_RUL);
	if(lobeRUL)
		lobeObjects.push_back(lobeRUL);
	MeshPtr lobeRML = mServices->patient()->getData<Mesh>(otLOBE_RML);
	if(lobeRML)
		lobeObjects.push_back(lobeRML);
	MeshPtr lobeRLL = mServices->patient()->getData<Mesh>(otLOBE_RLL);
	if(lobeRLL)
		lobeObjects.push_back(lobeRLL);
	
	std::map<QString, MeshPtr> tumors = mServices->patient()->getDataOfType<Mesh>(otTUMOR);
	std::vector<DataPtr> tumorObjects;
	for (const std::map<QString, MeshPtr>::value_type& item : tumors)
		tumorObjects.push_back(item.second);

	std::vector<DataPtr> noduleObjects;
	MeshPtr nodules = mServices->patient()->getData<Mesh>(otNODULES);
	if(nodules)
		noduleObjects.push_back(nodules);
	
	std::vector<DataPtr> lymphNodeObjects;
	MeshPtr lymphNodes = mServices->patient()->getData<Mesh>(otLYMPH_NODES);
	if(lymphNodes)
		lymphNodeObjects.push_back(lymphNodes);
	
	std::vector<DataPtr> spineObjects;
	MeshPtr spine = mServices->patient()->getData<Mesh>(otSPINE);
	if(spine)
		spineObjects.push_back(spine);
	
	std::vector<DataPtr> VenaCavaObjects;
	MeshPtr venaCava = mServices->patient()->getData<Mesh>(otVENA_CAVA);
	if(venaCava)
		VenaCavaObjects.push_back(venaCava);
	MeshPtr brachiocephalicVeins = mServices->patient()->getData<Mesh>(otBRACHIO_CEPHALIC_VEINS);
	if(brachiocephalicVeins)
		VenaCavaObjects.push_back(brachiocephalicVeins);
	
	std::vector<DataPtr> AortaObjects;
	MeshPtr aorticArch = mServices->patient()->getData<Mesh>(otAORTIC_ARCH);
	if(aorticArch)
		AortaObjects.push_back(aorticArch);
	MeshPtr ascendingAorta = mServices->patient()->getData<Mesh>(otASCENDING_AORTA);
	if(ascendingAorta)
		AortaObjects.push_back(ascendingAorta);
	MeshPtr descendingAorta = mServices->patient()->getData<Mesh>(otDESCENDING_AORTA);
	if(descendingAorta)
		AortaObjects.push_back(descendingAorta);
	
	std::vector<DataPtr> AzygosObjects;
	MeshPtr azygos = mServices->patient()->getData<Mesh>(otAZYGOS);
	if(azygos)
		AzygosObjects.push_back(azygos);
	
	std::vector<DataPtr> SubclavianObjects;
	MeshPtr subClavianArt = mServices->patient()->getData<Mesh>(otSUBCLAVIAN_ARTERY);
	if(subClavianArt)
		SubclavianObjects.push_back(subClavianArt);
	
	std::vector<DataPtr> pulmonaryArteriesObjects;
	MeshPtr pulmonaryArteries = mServices->patient()->getData<Mesh>(otPULMONARY_ARTERIES);
	if(pulmonaryArteries)
		pulmonaryArteriesObjects.push_back(pulmonaryArteries);

	std::vector<DataPtr> pulmonaryVeinsObjects;
	MeshPtr pulmonaryVeins = mServices->patient()->getData<Mesh>(otPULMONARY_VEINS);
	if(pulmonaryVeins)
		pulmonaryVeinsObjects.push_back(pulmonaryVeins);

	std::vector<DataPtr> heartObjects;
	MeshPtr heart = mServices->patient()->getData<Mesh>(otHEART);
	if(heart)
		heartObjects.push_back(heart);

	std::vector<DataPtr> esophagusObjects;
	MeshPtr esophagus = mServices->patient()->getData<Mesh>(otESOPHAGUS);
	if(esophagus)
		esophagusObjects.push_back(esophagus);
	
	ImagePtr registeredPet = mServices->patient()->getImage(imPET, istPET_REGISTERED);

	for(DataPtr object : lungObjects)
		widget->addObject(lsLUNG, object);
	for(DataPtr object : lobeObjects)
		widget->addObject(lsLOBE, object);
	for(DataPtr object : tumorObjects)
		widget->addObject(lsTUMOR, object);
	for(DataPtr object : noduleObjects)
		widget->addObject(lsNODULES, object);
	for(DataPtr object : lymphNodeObjects)
		widget->addObject(lsLYMPH_NODES, object);
	for(DataPtr object : spineObjects)
		widget->addObject(lsSPINE, object);
	for(DataPtr object : pulmonaryArteriesObjects)
		widget->addObject(lsPULMONARY_ARTERIES, object);
	for(DataPtr object : pulmonaryVeinsObjects)
		widget->addObject(lsPULMONARY_VEINS, object);
	for(DataPtr object : VenaCavaObjects)
		widget->addObject(lsVENA_CAVA, object);
	for(DataPtr object : AzygosObjects)
		widget->addObject(lsVENA_AZYGOS, object);
	for(DataPtr object : AortaObjects)
		widget->addObject(lsAORTA, object);
	for(DataPtr object : SubclavianObjects)
		widget->addObject(lsSUBCLAVIAN_ARTERY, object);
	for(DataPtr object : heartObjects)
		widget->addObject(lsHEART, object);
	for(DataPtr object : esophagusObjects)
		widget->addObject(lsESOPHAGUS, object);

	widget->addObject(lsPET_REGISTERED, registeredPet);
	
	widget->setViewGroupNumbers(viewGroupNumbers);
	
}

void FraxinusWorkflowState::setupTumorInformationWidget(TumorInformationWidget* widget, std::vector<unsigned int> viewGroupNumbers)
{
	std::map<QString, MeshPtr> tumors = mServices->patient()->getDataOfType<Mesh>(otTUMOR);
	std::vector<MeshPtr> tumorObjects;
	for (const std::map<QString, MeshPtr>::value_type& item : tumors)
		tumorObjects.push_back(item.second);

	widget->setTumorMeshes(tumorObjects);
}


void FraxinusWorkflowState::setupVBWidget(int flyThrough3DViewGroupNumber, int surfaceModel3DViewGroupNumber, int m2DViewGroupNumber)
{
	if(mEntered) // Called from a timer, which may come after the workflow step is left
	{
		this->setRTTInVBWidget();
		this->showRouteGuidance(flyThrough3DViewGroupNumber);
		this->startScopeExposure(flyThrough3DViewGroupNumber);
		this->setupViewOptionsInVBWidget(flyThrough3DViewGroupNumber, surfaceModel3DViewGroupNumber, m2DViewGroupNumber);
		if(viewService())
		{
			viewService()->zoomCamera3D(flyThrough3DViewGroupNumber, VB3DCameraZoomSetting::getZoomFactor());
		}

		//this->getVBWidget()->grabKeyboard(); //NB! This make this widget take all keyboard input. E.g. "R" doesn't work in this workflow step.
		//Actually, "R" seems to be a special case since it is from VTK. Other key input might work, but maybe not if the menu bar is off.
		//this->getVBWidget()->setFocus(); // Can't seem to get any affect from this regarding key input.

		mUpdateFocus = true;
		this->updateFocus();
	}
}

void FraxinusWorkflowState::updateFocus()
{
	if(mUpdateFocus)
	{
		FraxinusVBWidget* VBWidget = this->getVBWidget();
		// Moving focus while a mouse button is pressed cancels a click on a button
		if(VBWidget && QApplication::mouseButtons() == Qt::NoButton)
		{
			VBWidget->setFocus(Qt::ActiveWindowFocusReason);
		}
		QTimer::singleShot(500, this, SLOT(updateFocus()));
	}
}


void FraxinusWorkflowState::setupPinPointWidget(std::vector<unsigned int> viewGroupNumbers)
{
	PinpointWidget* pinPointWidget = this->getPinpointWidget();
	if (pinPointWidget)
	{
		this->setupViewOptionsForStructuresSelection(pinPointWidget->getStructuresSelectionWidget(), viewGroupNumbers);
		this->setupTumorInformationWidget(pinPointWidget->getTumorInformationWidget(), viewGroupNumbers);
	}
}

void FraxinusWorkflowState::setupProcedurePlanningWidget(std::vector<unsigned int> viewGroupNumbers)
{
	ProcedurePlanningWidget* procedurePlanningWidget = this->getProcedurePlanningWidget();
	if (procedurePlanningWidget)
		this->setupViewOptionsForStructuresSelection(procedurePlanningWidget->getStructuresSelectionWidget(), viewGroupNumbers);
}

void FraxinusWorkflowState::createRouteToTarget(bool makeRouteInformationFile)
{
	VisServicesPtr services = std::static_pointer_cast<VisServices>(mServices);
	RouteToTargetFilterPtr routeToTargetFilter = RouteToTargetFilterPtr(new RouteToTargetFilter(services, makeRouteInformationFile));
	std::vector<SelectDataStringPropertyBasePtr> input = routeToTargetFilter->getInputTypes();
	routeToTargetFilter->getOutputTypes();
	routeToTargetFilter->getOptions();
	
	routeToTargetFilter->setSmoothing(false);
	
	PointMetricPtr targetPoint = this->getTargetPoint();
	MeshPtr centerline = mServices->patient()->getData<Mesh>(otCENTERLINES);
	
	if(!targetPoint)
	{
		CX_LOG_WARNING() << "In FraxinusWorkflowState::createRouteToTarget: Cannot create route, no target point found";
		return;
	}
	if(!centerline)
	{
		CX_LOG_WARNING() << "In FraxinusWorkflowState::createRouteToTarget: Cannot create route, no airway centerline found";
		return;
	}

	this->createBranchList();

	if(mBranchList)
	{ //avoid reprocessing same centerline multiple times for every new target point set
		routeToTargetFilter->setBranchList(mBranchList);
		routeToTargetFilter->setReprocessCenterline(false);
	}

	input[0]->setValue(centerline->getUid());
	input[1]->setValue(targetPoint->getUid());

	PinpointWidget* pinPointWidget = this->getPinpointWidget();
	if(pinPointWidget)
	{
		routeToTargetFilter->setUseExtraAirwayPoints(pinPointWidget->getAirwayPointsOption());
	}

	routeToTargetFilter->setMaxGenerationForCameraRotation(MAX_GENERATION_FOR_AUTOMATIC_CAMERA_ROTATION);

	this->addRadiusToAirwayCenterlineIfMissing();

	std::vector<Vector3D> positionVector;
	positionVector.push_back(targetPoint->getCoordinate());
	std::vector<QString> lobeNameVector = FraxinusSegmentations::getLobeNameFromPositions(positionVector, mServices);
	if(!lobeNameVector.empty())
		routeToTargetFilter->setLobeOfTarget(lobeNameVector[0]);
	else
		routeToTargetFilter->setLobeOfTarget("");

	if(routeToTargetFilter->execute())
	{
		routeToTargetFilter->postProcess();
		mRouteToTargetPositions = routeToTargetFilter->getRoutePositions(true);
		mRouteToTargetCameraRotations = routeToTargetFilter->getCameraRotation();
		mRouteToTargetGenerationNumbers = routeToTargetFilter->getGenerationNumbers();
		mRouteToTargetRadius = routeToTargetFilter->getRadius();
		emit routeToTargetCreated();
	}
	mBranchList = routeToTargetFilter->getBranchList();
}

// Patients processed before the airway radius was stored in the smoothed centerline: Calculate and store it.
void FraxinusWorkflowState::addRadiusToAirwayCenterlineIfMissing()
{
	MeshPtr airwaysCenterline = mServices->patient()->getData<Mesh>(otAIRWAYS_CENTERLINES);
	ImagePtr airwaysVolume = mServices->patient()->getData<Image>(otAIRWAYS);
	QString radiusArrayName = AirwaysFromCenterline::getRadiusArrayName();
	bool radiusMissing = airwaysCenterline && !airwaysCenterline->getVtkPolyData()->GetPointData()->HasArray(radiusArrayName.toStdString().c_str());

	if(radiusMissing && AirwaysFromCenterline::addRadiusToCenterline(airwaysCenterline, airwaysVolume))
	{
		// Session save only writes the patient file, not data files. Save mesh directly (insertData() would trigger route recalculation).
		airwaysCenterline->save(mServices->patient()->getActivePatientFolder(), mServices->file());
		CX_LOG_INFO() << "Added airway radius to centerline: " << airwaysCenterline->getName();
	}
}

void FraxinusWorkflowState::setMeshOpacity(MeshPtr mesh, double opacity)
{
	if(mesh && opacity>=0 && opacity<=1)
	{
		QColor color = mesh->getColor();
		color.setAlphaF(opacity);
		mesh->setColor(color);
	}
}

/**
 * Create the branch list from the airway centerline, with the airway radius, if not done already.
 * Is also needed on restart of Fraxinus, as the branch list is deleted on shut down.
 */
void FraxinusWorkflowState::createBranchList()
{
	MeshPtr centerline = mServices->patient()->getData<Mesh>(otCENTERLINES);
	if(!mBranchList && centerline)
	{
		AirwaysFromCenterlinePtr airwaysFromCLPtr = AirwaysFromCenterlinePtr(new AirwaysFromCenterline());
		airwaysFromCLPtr->processCenterline(centerline);
		mBranchList = airwaysFromCLPtr->getBranchList();
		mBranchList->setBranchCode();
	}
	if(mBranchList && !mBranchList->isRadiusAvailable())
	{
		mBranchList->setRadius(mServices->patient()->getData<Image>(otAIRWAYS));
	}
}

void FraxinusWorkflowState::deleteBranchList()
{
	mBranchList.reset();
}
void FraxinusWorkflowState::cleanupVBWidget()
{
	this->mUpdateFocus = false;
	this->hideRouteGuidance();
	this->stopScopeExposure();
	this->hideFlyThroughAirways();
	//this->getVBWidget()->releaseKeyboard();
	//this->getVBWidget()->clearFocus();
}

/// Add the airway walls to the fly-through view: with cartilage rings if enabled and available. Swap when this changes.
void FraxinusWorkflowState::showFlyThroughAirways(int flyThrough3DViewGroupNumber)
{
	mFlyThroughAirwaysViewGroupNumber = flyThrough3DViewGroupNumber;
	mFlyThroughAirways.reset();
	this->updateFlyThroughAirways();
	connect(settings(), &Settings::valueChangedFor, this, &FraxinusWorkflowState::airwayWallDetailSettingChanged, Qt::UniqueConnection);
	connect(mServices->patient().get(), &PatientModelService::dataAddedOrRemoved, this, &FraxinusWorkflowState::updateFlyThroughAirways, Qt::UniqueConnection);
}

void FraxinusWorkflowState::hideFlyThroughAirways()
{
	disconnect(settings(), &Settings::valueChangedFor, this, &FraxinusWorkflowState::airwayWallDetailSettingChanged);
	disconnect(mServices->patient().get(), &PatientModelService::dataAddedOrRemoved, this, &FraxinusWorkflowState::updateFlyThroughAirways);
	mFlyThroughAirwaysViewGroupNumber = -1;
	mFlyThroughAirways.reset();
}

void FraxinusWorkflowState::airwayWallDetailSettingChanged(QString key)
{
	if(key == FraxinusSettingKeys::airwayWallDetail())
	{
		this->updateFlyThroughAirways();
	}
}

/// Show the airway walls that should be in the fly-through view, if they are not already shown
void FraxinusWorkflowState::updateFlyThroughAirways()
{
	ViewGroupDataPtr viewGroup = viewService() ? viewService()->getGroup(mFlyThroughAirwaysViewGroupNumber) : ViewGroupDataPtr();
	MeshPtr airwayWalls = FraxinusAirwayWalls::getFlyThroughAirwayWalls(mServices->patient());
	if(viewGroup && airwayWalls && airwayWalls != mFlyThroughAirways.lock()) // A recreated mesh has the same uid
	{
		std::vector<DataPtr> allAirwayWalls = this->getAirwayWallsForOpacity();
		for(DataPtr data : allAirwayWalls)
		{
			viewGroup->removeData(data->getUid());
		}
		viewGroup->addData(airwayWalls->getUid());
		mFlyThroughAirways = airwayWalls;
	}
	this->addAirwayWallsToOpacityControls(); // also airway walls made after the view was set up
}

/// The opacity buttons of the VB widget apply to all airway walls that can be shown in the fly-through view
void FraxinusWorkflowState::addAirwayWallsToOpacityControls()
{
	// To the view selection widget, which keeps each uid once: this is called on every change of the patient data while the fly-through view is shown
	FraxinusVBWidget* VBWidget = this->getVBWidget();
	ViewSelectionWidget* viewSelectionWidget = VBWidget ? VBWidget->getViewSelectionWidget() : nullptr;
	for(DataPtr object : this->getAirwayWallsForOpacity())
	{
		if(viewSelectionWidget)
		{
			viewSelectionWidget->addObjectToTubeView(object);
		}
	}
}

/// The airway wall meshes that can be shown in the fly-through view
std::vector<DataPtr> FraxinusWorkflowState::getAirwayWallsForOpacity() const
{
	std::vector<DataPtr> retval;
	MeshPtr airwayWalls = mServices->patient()->getData<Mesh>(otAIRWAYS_ENHANCED);
	MeshPtr detailedAirwayWalls = mServices->patient()->getData<Mesh>(otAIRWAYS_ENHANCED_DETAILED);
	if(airwayWalls)
	{
		retval.push_back(airwayWalls);
	}
	if(detailedAirwayWalls)
	{
		retval.push_back(detailedAirwayWalls);
	}
	return retval;
}

void FraxinusWorkflowState::showRouteGuidance(int flyThrough3DViewGroupNumber)
{
	this->hideRouteGuidance();
	ViewServicePtr views = viewService();
	if(this->active() && views) // May be called from a timer after the state is exited
	{
		mRouteGuidanceRep = RouteGuidanceRep::New(mServices->tracking(), mServices->spaceProvider());
		mRouteGuidanceRep->setRoute(mRouteToTargetPositions, mRouteToTargetGenerationNumbers, mRouteToTargetRadius);
		mRouteGuidanceViewGroupNumber = flyThrough3DViewGroupNumber;
		this->addRouteGuidanceToView();
		// A layout change replaces the views in the group
		connect(views.get(), &ViewService::activeLayoutChanged, this, &FraxinusWorkflowState::addRouteGuidanceToView, Qt::UniqueConnection);
	}
}

void FraxinusWorkflowState::addRouteGuidanceToView()
{
	ViewPtr oldView = mRouteGuidanceView.lock();
	ViewPtr newView = (mRouteGuidanceRep && viewService()) ? viewService()->get3DView(mRouteGuidanceViewGroupNumber) : ViewPtr();
	if(oldView != newView)
	{
		if(oldView)
		{
			oldView->removeRep(mRouteGuidanceRep);
		}
		if(newView)
		{
			newView->addRep(mRouteGuidanceRep);
		}
		mRouteGuidanceView = newView;
	}
}

void FraxinusWorkflowState::hideRouteGuidance()
{
	ViewServicePtr views = viewService();
	if(views)
	{
		disconnect(views.get(), &ViewService::activeLayoutChanged, this, &FraxinusWorkflowState::addRouteGuidanceToView);
	}
	ViewPtr view = mRouteGuidanceView.lock();
	if(view && mRouteGuidanceRep)
	{
		view->removeRep(mRouteGuidanceRep);
	}
	mRouteGuidanceRep.reset();
	mRouteGuidanceView.reset();
	mRouteGuidanceViewGroupNumber = -1;
}

void FraxinusWorkflowState::startScopeExposure(int flyThrough3DViewGroupNumber)
{
	this->stopScopeExposure();
	// May be called from a timer after the state is exited
	ViewGroupDataPtr viewGroup = (this->active() && viewService()) ? viewService()->getGroup(flyThrough3DViewGroupNumber) : ViewGroupDataPtr();
	if(viewGroup)
	{
		this->createBranchList();
		ScopeExposure exposure;
		exposure.setAirways(mBranchList);
		if(!exposure.hasAirways())
		{
			CX_LOG_WARNING() << "No airway centerline with radius found. The light in the fly-through view will not adjust to the airway size.";
		}
		mScopeExposureController.reset(new ScopeExposureController(mServices->tracking(), mServices->spaceProvider(), viewGroup, exposure));
	}
}

void FraxinusWorkflowState::stopScopeExposure()
{
	mScopeExposureController.reset();
}

// --------------------------------------------------------
// --------------------------------------------------------

PatientWorkflowState::PatientWorkflowState(QState* parent, RegServicesPtr services) :
	FraxinusWorkflowState(parent, "FraxinusPatientUid", "New/Load Patient", services, true),
	mRegServices(services)
{
}

PatientWorkflowState::~PatientWorkflowState()
{}

QIcon PatientWorkflowState::getIcon() const
{
	return QIcon(":/icons/icons/patient.svg");
}

void PatientWorkflowState::onEntry(QEvent * event)
{
	FraxinusWorkflowState::onEntry(event);
	this->addDataToView();
	mNewLoadPatientWidget = this->getNewLoadPatientWidget();
	if(mNewLoadPatientWidget)
	{
		connect(mNewLoadPatientWidget, &NewLoadPatientWidget::dataImportCompleted,
		        this, &PatientWorkflowState::runSegmentation);
		connect(mNewLoadPatientWidget, &NewLoadPatientWidget::runSegmentationClicked,
		        this, &PatientWorkflowState::runSegmentation);
		connect(mNewLoadPatientWidget, &NewLoadPatientWidget::existingPatientLoaded,
		        this, &PatientWorkflowState::onExistingPatientLoaded);
	}
}

void PatientWorkflowState::onExit(QEvent * event)
{
	if(mNewLoadPatientWidget)
	{
		disconnect(mNewLoadPatientWidget, &NewLoadPatientWidget::dataImportCompleted,
		           this, &PatientWorkflowState::runSegmentation);
		disconnect(mNewLoadPatientWidget, &NewLoadPatientWidget::runSegmentationClicked,
		           this, &PatientWorkflowState::runSegmentation);
		disconnect(mNewLoadPatientWidget, &NewLoadPatientWidget::existingPatientLoaded,
		           this, &PatientWorkflowState::onExistingPatientLoaded);
	}
	// Deliberately NOT disconnecting mFraxinusSegmentations::segmentationFinished here:
	// segmentation keeps running in the background across tab switches, and this is the
	// only signal that tells this state (and the widget) it has completed. Disconnecting
	// it on exit left the widget stuck showing "Segmentation status" and the Run
	// Segmentation button disabled forever if the user switched tabs while it was running.
	FraxinusWorkflowState::onExit(event);
}

bool PatientWorkflowState::canEnter() const
{
	return true;
}

void PatientWorkflowState::addDataToView()
{
	ImagePtr ctImage = this->getCTImage();

	//Assuming 3D
	ViewGroupDataPtr viewGroup0_3D = viewService()->getGroup(0);
	if(ctImage)
	{
		this->setTransferfunction3D("Default", ctImage);
		viewGroup0_3D->addData(ctImage->getUid());
	}
}

void PatientWorkflowState::onExistingPatientLoaded()
{
	if(mServices->patient()->getData<Mesh>(otAIRWAYS_CENTERLINES))
		emit goToPinpointWorkflow();
}

void PatientWorkflowState::runSegmentation()
{
	NewLoadPatientWidget* loadWidget = this->getNewLoadPatientWidget();
	if (!loadWidget)
		return;

	loadWidget->segmentationStarted();

	if (!mFraxinusSegmentations)
		mFraxinusSegmentations = FraxinusSegmentationsPtr(new FraxinusSegmentations(mRegServices));

	this->getCTImageCopied();

	mFraxinusSegmentations->setProcessingInfoParentWidget(loadWidget->getProcessingInfoGroup());
	mFraxinusSegmentations->startSegmentationWithOptions(
	        loadWidget->isAirwaysChecked(),
	        loadWidget->isLymphNodesChecked(),
	        loadWidget->isHeartChecked(),
	        loadWidget->isMediumOrgansChecked(),
	        loadWidget->isSmallOrgansChecked(),
	        loadWidget->isTumorsChecked(),
	        loadWidget->isLungVesselsChecked(),
	        loadWidget->isLungLobesChecked());

	connect(mFraxinusSegmentations.get(), &FraxinusSegmentations::segmentationFinished,
	        this, &PatientWorkflowState::segmentationFinished, Qt::UniqueConnection);
	connect(mFraxinusSegmentations.get(), &FraxinusSegmentations::segmentationFinished,
	        loadWidget, &NewLoadPatientWidget::segmentationFinished, Qt::UniqueConnection);
}

void PatientWorkflowState::setImportWorkflowState(ImportWorkflowState* state)
{
	mImportWorkflowState = state;
}

// --------------------------------------------------------
// --------------------------------------------------------

ImportWorkflowState::ImportWorkflowState(QState* parent, RegServicesPtr services) :
	FraxinusWorkflowState(parent, "FraxinusImportUid", "Import", services, false)
{
}

ImportWorkflowState::~ImportWorkflowState()
{}

void ImportWorkflowState::enableAction(bool enable)
{
	WorkflowState::enableAction(enable);
}

void ImportWorkflowState::onEntry(QEvent * event)
{
	FraxinusWorkflowState::onEntry(event);
	this->addDataToView();
}

void ImportWorkflowState::onExit(QEvent * event)
{
	ImagePtr ctImage = this->getCTImage();
	if(ctImage)
	{
		ctImage->setInitialWindowLevel(-1, -1);
	}
	FraxinusWorkflowState::onExit(event);
}

QIcon ImportWorkflowState::getIcon() const
{
	return QIcon(":/icons/icons/import.svg");
}

bool ImportWorkflowState::canEnter() const
{
	return mServices->patient()->isPatientValid();
}

void ImportWorkflowState::addDataToView()
{
	ImagePtr ctImage = this->getCTImage();
	
	//Assuming 3D ACS
	ViewGroupDataPtr viewGroup0_3D = viewService()->getGroup(0);
	if(ctImage)
	{
		ctImage->setInitialWindowLevel(-1, -1);
		this->setTransferfunction3D("Default", ctImage);
		this->setTransferfunction2D("2D CT Lung", ctImage);
		viewGroup0_3D->addData(ctImage->getUid());
	}
	
	ViewGroupDataPtr viewGroup1_2D = viewService()->getGroup(1);
	viewGroup1_2D->getGroup2DZoom()->set(0.1);
	viewGroup1_2D->getGlobal2DZoom()->set(0.1);
	if(ctImage)
		viewGroup1_2D->addData(ctImage->getUid());
}

// --------------------------------------------------------
// --------------------------------------------------------

ProcessWorkflowState::ProcessWorkflowState(QState* parent, RegServicesPtr services) :
	FraxinusWorkflowState(parent, "FraxinusProcessUid", "Process", services, false)
{
	mFraxinusSegmentations = FraxinusSegmentationsPtr(new FraxinusSegmentations(services));
}

ProcessWorkflowState::~ProcessWorkflowState()
{}

void ProcessWorkflowState::enableAction(bool enable)
{
	WorkflowState::enableAction(enable);
	if(mAction)
		mAction->setVisible(false);
}

QIcon ProcessWorkflowState::getIcon() const
{
	return QIcon(":/icons/icons/processing.svg");
}

void ProcessWorkflowState::onEntry(QEvent * event)
{
	FraxinusWorkflowState::onEntry(event);
	this->addDataToView();

	this->getCTImageCopied(); //Makes sure CT Image Copied is created before segmentation is started

	NewLoadPatientWidget* loadWidget = this->getNewLoadPatientWidget();
	if(loadWidget && mServices->patient()->getData<Mesh>(otAIRWAYS_CENTERLINES))
	{
		// Segmentation was already performed in the Patient state; skip directly to next step.
		QTimer::singleShot(0, this, SLOT(segmentationFinishedSlot()));
	}
	else if(loadWidget)
	{
		mFraxinusSegmentations->setProcessingInfoParentWidget(loadWidget->getProcessingInfoGroup());
		mFraxinusSegmentations->startSegmentationWithOptions(
		        loadWidget->isAirwaysChecked(),
		        loadWidget->isLymphNodesChecked(),
		        loadWidget->isHeartChecked(),
		        loadWidget->isMediumOrgansChecked(),
		        loadWidget->isSmallOrgansChecked(),
		        loadWidget->isTumorsChecked(),
		        loadWidget->isLungVesselsChecked(),
		        loadWidget->isLungLobesChecked());
	}
	else
	{
		mFraxinusSegmentations->createSelectSegmentationBox();
	}
	connect(mFraxinusSegmentations.get(), &FraxinusSegmentations::segmentationFinished, this, &ProcessWorkflowState::segmentationFinishedSlot);

	//Setting Pinpoint workflow active here, in case segmentation is run manuelly if automatic segmentation fails.
	QObject* parentWorkFlow = this->parent();
	QList<FraxinusWorkflowState *> allWorkflows = parentWorkFlow->findChildren<FraxinusWorkflowState *>();
	for (int i = 0; i < allWorkflows.size(); i++)
		if (allWorkflows[i]->getName() == "Set target")
		{
			allWorkflows[i]->enableAction(true);
			break;
		}
}

void ProcessWorkflowState::segmentationFinishedSlot()
{
	emit segmentationFinished();
}

bool ProcessWorkflowState::canEnter() const
{
	if(this->getCTImage())
		return true;
	else if(mFraxinusSegmentations->findAndLabelThoraxCT())
			return true;
	else
		return false;
}

void ProcessWorkflowState::addDataToView()
{
	MeshPtr airways = mServices->patient()->getData<Mesh>(otAIRWAYS_ENHANCED_COPY);
	if(!airways)
		airways = mServices->patient()->getData<Mesh>(otAIRWAYS);
	ImagePtr ctImage = this->getCTImage();
	
	
	//Assuming 3D
	ViewGroupDataPtr viewGroup0_3D = viewService()->getGroup(0);
	if(airways)
		viewGroup0_3D->addData(airways->getUid());
	else if(ctImage)
	{
		ctImage->setInitialWindowLevel(-1, -1);
		this->setTransferfunction3D("Default", ctImage);
		this->setTransferfunction2D("2D CT Lung", ctImage);
		viewGroup0_3D->addData(ctImage->getUid());
	}
	
	//Assuming ACS
	ViewGroupDataPtr viewGroup1_2D = viewService()->getGroup(1);
	viewGroup1_2D->getGroup2DZoom()->set(0.2);
	viewGroup1_2D->getGlobal2DZoom()->set(0.2);
	if(ctImage)
		viewGroup1_2D->addData(ctImage->getUid());
}

void ProcessWorkflowState::onExit(QEvent * event)
{
	//Set tooltip offset to 0 after loading patient.
	//If Fraxinus is closed when EBUS simulator is running the offset used in the simulator will remain in the patient file.
	ToolPtr tool = mServices->tracking()->getManualTool();
	tool->setTooltipOffset(0);

	disconnect(mFraxinusSegmentations.get(), &FraxinusSegmentations::segmentationFinished, this, &ProcessWorkflowState::segmentationFinishedSlot);
	mFraxinusSegmentations->close();
	
	FraxinusWorkflowState::onExit(event);
}

// --------------------------------------------------------
// --------------------------------------------------------

PinpointWorkflowState::PinpointWorkflowState(QState* parent, RegServicesPtr services) :
	FraxinusWorkflowState(parent, "FraxinusPinpointUid", "Set target", services, false),
	mPointChanged(false),
	m3DViewGroupNumber(0),
	m2DViewGroupNumber(1)
{
	connect(mServices->session().get(), &SessionStorageService::sessionChanged, this, &PinpointWorkflowState::onPatientChanged, Qt::UniqueConnection);
}

PinpointWorkflowState::~PinpointWorkflowState()
{}

QIcon PinpointWorkflowState::getIcon() const
{
	return QIcon(":/icons/icons/pinpoint.svg");
}

void PinpointWorkflowState::onEntry(QEvent * event)
{
	viewService()->setCenterToTool2D(false);

	FraxinusWorkflowState::onEntry(event);
	this->addDataToView();
	std::vector<unsigned int> viewGroupNumbers = {m3DViewGroupNumber, m2DViewGroupNumber};
	this->setupPinPointWidget(viewGroupNumbers);
	
	PinpointWidget* pinPointWidget = this->getPinpointWidget();
	PointMetricPtr targetPoint = this->getTargetPoint();
	if(!targetPoint && pinPointWidget)
	{
		// Auto-created fallback (no target set yet): seed it inside the CT volume rather
		// than at the active tool's tip, which has no meaningful position at this point.
		pinPointWidget->createPointMetricAtImageCenter();
		targetPoint = this->getTargetPoint();
	}

	if(targetPoint)
	{
		ViewGroupDataPtr viewGroup0_3D = viewService()->getGroup(m3DViewGroupNumber);
		ViewGroupDataPtr viewGroup1_2D = viewService()->getGroup(m2DViewGroupNumber);
		if(viewGroup0_3D)
			viewGroup0_3D->addData(targetPoint->getUid());
		if(viewGroup1_2D)
			viewGroup1_2D->addData(targetPoint->getUid());
		connect(targetPoint.get(), &Data::transformChanged, this, &PinpointWorkflowState::pointChanged, Qt::UniqueConnection);
	}

	this->showViaPoints(pinPointWidget->getAirwayPointsOption());

//	CameraControlPtr camera_control = viewService()->getCameraControl();
//	if(camera_control)
//	{
//		int viewGroupNumber3D = 0;
//		ViewPtr view_3D = viewService()->get3DView(viewGroupNumber3D);
//		camera_control->setView(view_3D);
//		camera_control->setAnteriorView();
//	}

	if(pinPointWidget)
	{
		connect(pinPointWidget, &PinpointWidget::updateTargetPointFromManualTool, this, &PinpointWorkflowState::updateTargetPoint);
		connect(pinPointWidget, &PinpointWidget::targetMetricSet, this, &PinpointWorkflowState::dataAddedOrRemovedSlot, Qt::UniqueConnection);
		connect(pinPointWidget, &PinpointWidget::targetMetricSet, this, &PinpointWorkflowState::targetMetricSet, Qt::UniqueConnection);
		connect(pinPointWidget, &PinpointWidget::updateRoute, this, &PinpointWorkflowState::pointChanged, Qt::UniqueConnection);
		connect(pinPointWidget, &PinpointWidget::showViaPoints, this, &PinpointWorkflowState::showViaPoints, Qt::UniqueConnection);
		connect(pinPointWidget, &PinpointWidget::useLungWindow, this, &PinpointWorkflowState::setLungWindow, Qt::UniqueConnection);
		connect(pinPointWidget, &PinpointWidget::useAbdomenWindow, this, &PinpointWorkflowState::setAbdomenWindow, Qt::UniqueConnection);

		StructuresSelectionWidget* structureSelectionWidget = pinPointWidget->getStructuresSelectionWidget();
		if(structureSelectionWidget)
		{
			structureSelectionWidget->onEntry();
			if(mServices->patient()->getData<Mesh>(otTUMOR))
				structureSelectionWidget->turnOnStructure(lsTUMOR);
		}

		TumorInformationWidget* tumorInformationWidget = pinPointWidget->getTumorInformationWidget();
		if(tumorInformationWidget)
			tumorInformationWidget->onEntery();
	}

	this->setPointPickerIn3Dview(true);
	//QTimer::singleShot(0, this, SLOT(setDefaultCameraStyle()));

	mUpdateTargetAllowed = false;
	this->setManualToolToTargetPosition();
	mUpdateTargetAllowed = true;
}
bool PinpointWorkflowState::canEnter() const
{
	if(mServices->patient()->getData<Mesh>(otAIRWAYS_CENTERLINES))
		return true;

	return false;
}

void PinpointWorkflowState::onPatientChanged()
{
	if(!mServices->session()->isValid())
		return;

	mBranchList.reset();

	this->pointChanged();
	this->setRTTInVBWidget();
}

void PinpointWorkflowState::dataAddedOrRemovedSlot()
{
	PointMetricPtr targetPoint = this->getTargetPoint();
	MeshPtr centerline = mServices->patient()->getData<Mesh>(otAIRWAYS_CENTERLINES);
	MeshPtr routeToTarget = this->getRouteToTarget();
	
	if(targetPoint && centerline && !routeToTarget)
		this->createRoute();
}

void PinpointWorkflowState::setManualToolToTargetPosition()
{
	PointMetricPtr target = getTargetPoint();
	if(!target)
		return;
	Vector3D targetPosition = target->getCoordinate();
	ToolPtr manualTool = mServices->tracking()->getManualTool();
	if(!manualTool)
		return;
	Transform3D rMpr = mServices->patient()->get_rMpr();
	Transform3D manualTool_prMt = manualTool->get_prMt();
	Transform3D manualTool_rMt = rMpr*manualTool_prMt;
	manualTool_rMt(0,3) = targetPosition(0);
	manualTool_rMt(1,3) = targetPosition(1);
	manualTool_rMt(2,3) = targetPosition(2);
	manualTool->set_prMt(rMpr.inverse()*manualTool_rMt);
	mServices->patient()->setCenter(targetPosition);
}

void PinpointWorkflowState::createRoute()
{
	PointMetricPtr targetPoint = this->getTargetPoint();
	if(!targetPoint)
		return;
	MeshPtr oldRouteToTarget = this->getRouteToTarget();
	if(!oldRouteToTarget)
	{
		this->createRouteToTarget(true);
		mPointChanged = false;
		this->showRouteToTarget();
		connect(targetPoint.get(), &PointMetric::transformChanged, this, &PinpointWorkflowState::pointChanged, Qt::UniqueConnection);
	}
	else if(mPointChanged)
	{
		this->deleteOldRouteToTarget();
		this->createRouteToTarget(true);
		this->showRouteToTarget();
	}
}

void PinpointWorkflowState::pointChanged()
{
	mPointChanged = true;
	this->createRoute();
	mUpdateTargetAllowed = true;
}

void PinpointWorkflowState::updateTargetPoint()
{
	if(!mUpdateTargetAllowed)
		return;
	mUpdateTargetAllowed = false;
	PointMetricPtr target = this->getTargetPoint();
	if(target)
	{
		Vector3D p_ref = mServices->spaceProvider()->getActiveToolTipPoint(CoordinateSystem::reference(), true);
		target->setCoordinate(p_ref);
	}
	mUpdateTargetAllowed = true;
}

void PinpointWorkflowState::showTargetPoint(bool show)
{
	this->showPointMetric(this->getTargetPoint(), show);
}

void PinpointWorkflowState::showViaPoints(bool show)
{
	std::map<QString, PointMetricPtr> airwayMetrics = mServices->patient()->getDataOfTypeWithUidContaining<PointMetric>(RouteToTargetFilter::getExtraAirwayPointUidPrefix());
	for (const std::map<QString, PointMetricPtr>::value_type& item : airwayMetrics)
	{
		this->showPointMetric(item.second, show);
	}
}

void PinpointWorkflowState::showPointMetric(PointMetricPtr point, bool show)
{
	ViewGroupDataPtr viewGroup0_3D = viewService()->getGroup(m3DViewGroupNumber);
	ViewGroupDataPtr viewGroup1_2D = viewService()->getGroup(m2DViewGroupNumber);
	if(viewGroup0_3D)
	{
		if (show)
			viewGroup0_3D->addData(point->getUid());
		else
			viewGroup0_3D->removeData(point->getUid());
	}
	if(viewGroup1_2D)
	{
		if (show)
			viewGroup1_2D->addData(point->getUid());
		else
			viewGroup1_2D->removeData(point->getUid());
	}
}

void PinpointWorkflowState::showRouteToTarget()
{
	MeshPtr routeToTarget = this->getRouteToTarget();
	MeshPtr extendedRouteToTarget = this->getExtendedRouteToTarget();
	ViewGroupDataPtr viewGroup0_3D = viewService()->getGroup(0);
	ViewGroupDataPtr viewGroup1_2D = viewService()->getGroup(1);
	if(routeToTarget && extendedRouteToTarget && viewGroup0_3D && viewGroup1_2D)
	{
		viewGroup0_3D->addData(extendedRouteToTarget->getUid());
		viewGroup0_3D->addData(routeToTarget->getUid());
		viewGroup1_2D->addData(extendedRouteToTarget->getUid());
		viewGroup1_2D->addData(routeToTarget->getUid());
	}
}

	void PinpointWorkflowState::setLungWindow()
	{
		ImagePtr CTimage = this->getCTImage();
		if(CTimage)
			this->setTransferfunction2D("2D CT Lung", CTimage);
	}

	void PinpointWorkflowState::setAbdomenWindow()
	{
		ImagePtr CTimage = this->getCTImage();
		if(CTimage)
			this->setTransferfunction2D("2D CT Abdomen", CTimage);
	}

void PinpointWorkflowState::addDataToView()
{
	ImagePtr ctImage = this->getCTImage();
	
	MeshPtr airways = mServices->patient()->getData<Mesh>(otAIRWAYS_ENHANCED_COPY);
	if(!airways)
		airways = mServices->patient()->getData<Mesh>(otAIRWAYS);
	MeshPtr nodules = mServices->patient()->getData<Mesh>(otNODULES);
	
	InteractiveClipperPtr clipper = this->enableInvertedClipper("Any", true);
	clipper->addData(this->getCTImage());
	
	ViewGroupDataPtr viewGroup0_3D = viewService()->getGroup(0);
	if(airways)
	{
		this->setMeshOpacity(airways, 0.5);
		viewGroup0_3D->addData(airways->getUid());
		QTimer::singleShot(0, this, SLOT(setDefaultCameraStyle()));
	}

	ViewGroupDataPtr viewGroup1_2D = viewService()->getGroup(1);

	if(nodules)
	{
		viewGroup0_3D->addData(nodules->getUid());
		viewGroup1_2D->addData(nodules->getUid());
	}

	this->showRouteToTarget();

	this->setTransferfunction2D("2D CT Lung", ctImage);
	viewGroup1_2D->getGroup2DZoom()->set(0.3);
	viewGroup1_2D->getGlobal2DZoom()->set(0.3);
	if(ctImage)
		viewGroup1_2D->addData(ctImage->getUid());
}

void PinpointWorkflowState::deleteOldRouteToTarget()
{
	PointMetricPtr target = this->getTargetPoint();
	if(!target)
		return;

	QString targetName = target->getName();
	std::map<QString, MeshPtr> datas = mServices->patient()->getDataOfType<Mesh>();
	for (const std::map<QString, MeshPtr>::value_type& item : datas)
	{
		if (item.first.contains(targetName))
			mServices->patient()->removeData(item.second->getUid());
	}
}

void PinpointWorkflowState::onExit(QEvent * event)
{
	viewService()->setCenterToTool2D(true);

	ToolPtr manualTool = mServices->tracking()->getManualTool();
	if(manualTool)
		disconnect(manualTool.get(), &Tool::toolTransformAndTimestamp, this, &PinpointWorkflowState::updateTargetPoint);

	MeshPtr airways = mServices->patient()->getData<Mesh>(otAIRWAYS);
	if(airways)
		this->setMeshOpacity(airways, 1.0);

	PinpointWidget* pinPointWidget = this->getPinpointWidget();
	if(pinPointWidget)
		pinPointWidget->setLungWindowButtonOn();
	TumorInformationWidget* tumorInformationWidget = pinPointWidget->getTumorInformationWidget();
	if(tumorInformationWidget)
		tumorInformationWidget->onExit();

	this->setLungWindow();
	this->setPointPickerIn3Dview(false);
	FraxinusWorkflowState::onExit(event);
}


// --------------------------------------------------------
// --------------------------------------------------------

VirtualBronchoscopyFlyThroughWorkflowState::VirtualBronchoscopyFlyThroughWorkflowState(QState* parent, RegServicesPtr services)
	: FraxinusWorkflowState(parent, "VirtualBronchoscopyFlyThroughUid", "Virtual Bronchoscopy Fly Through", services, false)
	, mFlyThrough3DViewGroupNumber(2)
	, mSurfaceModel3DViewGroupNumber(0)
	, m2DViewGroupNumber(1)
{
	connect(mServices->session().get(), &SessionStorageService::sessionChanged, this, &VirtualBronchoscopyFlyThroughWorkflowState::deleteBranchList, Qt::UniqueConnection);
}

VirtualBronchoscopyFlyThroughWorkflowState::~VirtualBronchoscopyFlyThroughWorkflowState()
{}

QIcon VirtualBronchoscopyFlyThroughWorkflowState::getIcon() const
{
	return QIcon(":/icons/icons/vb_2.svg");
}

void VirtualBronchoscopyFlyThroughWorkflowState::onEntry(QEvent * event)
{
	FraxinusWorkflowState::onEntry(event, false);
	this->addDataToView();
	
	FraxinusVBWidget* FraxinusVBWidgetPtr = this->getVBWidget();
	if(FraxinusVBWidgetPtr)
	{
		StructuresSelectionWidget* structureSelectionWidget = FraxinusVBWidgetPtr->getStructuresSelectionWidget();
		if(structureSelectionWidget)
			structureSelectionWidget->onEntry();
	}

	FraxinusEBUSSimulatorWidget* EBUSSimulatorWidget = FraxinusVBWidgetPtr ? FraxinusVBWidgetPtr->getEBUSSimulatorWidget() : nullptr;
	if(EBUSSimulatorWidget)
	{
		ImagePtr ctImage_copied = this->getCTImageCopied();
		EBUSSimulatorWidget->setCTImage(ctImage_copied);
		this->setTransferfunction2D("2D CT Abdomen", ctImage_copied);
		connect(this, &VirtualBronchoscopyFlyThroughWorkflowState::aboutToExit, EBUSSimulatorWidget, &FraxinusEBUSSimulatorWidget::stopEBUSSimulatorOnWorkflowExitSlot);
	}

	QTimer::singleShot(0, this, [=](){this->setVBFlythroughCameraStyle(mFlyThrough3DViewGroupNumber, mSurfaceModel3DViewGroupNumber, m2DViewGroupNumber);});
}

void VirtualBronchoscopyFlyThroughWorkflowState::onExit(QEvent * event)
{
	this->cleanupVBWidget();
	FraxinusWorkflowState::onExit(event);
}

void VirtualBronchoscopyFlyThroughWorkflowState::addDataToView()
{
	ImagePtr ctImage = this->getCTImage();
	ImagePtr ctImage_copied = this->getCTImageCopied();
	MeshPtr routeToTarget = this->getRouteToTarget();
	MeshPtr extendedRouteToTarget = this->getExtendedRouteToTarget();
	MeshPtr airways = mServices->patient()->getData<Mesh>(otAIRWAYS_ENHANCED_COPY);
	if(!airways)
		airways = mServices->patient()->getData<Mesh>(otAIRWAYS);
	PointMetricPtr targetPoint = this->getTargetPoint();
		MeshPtr nodules = mServices->patient()->getData<Mesh>(otNODULES);
	//DistanceMetricPtr distanceToTargetMetric = this->getDistanceToTargetMetric();
	
	
	InteractiveClipperPtr clipper = this->enableInvertedClipper("Any", true);
	clipper->addData(this->getCTImage());
	
	ViewGroupDataPtr viewGroup0_3D = viewService()->getGroup(mSurfaceModel3DViewGroupNumber);
	this->setTransferfunction3D("Default", ctImage);
	if(ctImage)
		viewGroup0_3D->addData(ctImage->getUid());
	if(airways)
	{
		this->setMeshOpacity(airways, 1.0);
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
	
	ViewGroupDataPtr viewGroup1_2D = viewService()->getGroup(1);
	viewGroup1_2D->getGroup2DZoom()->set(0.4);
	viewGroup1_2D->getGlobal2DZoom()->set(0.4);
	if(ctImage)
		viewGroup1_2D->addData(ctImage->getUid());
	if(targetPoint)
		viewGroup1_2D->addData(targetPoint->getUid());
	if(nodules)
		viewGroup1_2D->addData(nodules->getUid());

	
	ViewGroupDataPtr viewGroup2_3D = viewService()->getGroup(mFlyThrough3DViewGroupNumber);
	this->setTransferfunction3D("3D CT Virtual Bronchoscopy", ctImage_copied);
	if(targetPoint)
		viewGroup2_3D->addData(targetPoint->getUid());
	this->showFlyThroughAirways(mFlyThrough3DViewGroupNumber);
}

bool VirtualBronchoscopyFlyThroughWorkflowState::canEnter() const
{
	PointMetricPtr targetPoint = this->getTargetPoint();
	MeshPtr centerline = mServices->patient()->getData<Mesh>(otAIRWAYS_CENTERLINES);
	MeshPtr routeToTarget = this->getRouteToTarget();
	return targetPoint && centerline && routeToTarget;
}


// --------------------------------------------------------
// --------------------------------------------------------

VirtualBronchoscopyCutPlanesWorkflowState::VirtualBronchoscopyCutPlanesWorkflowState(QState* parent, RegServicesPtr services) :
	FraxinusWorkflowState(parent, "VirtualBronchoscopyCutPlanesUid", "Virtual Bronchoscopy Cut Planes", services, false)
, mFlyThrough3DViewGroupNumber(2)
, mSurfaceModel3DViewGroupNumber(0)
, m2DViewGroupNumber(1)
{
	connect(mServices->session().get(), &SessionStorageService::sessionChanged, this, &VirtualBronchoscopyCutPlanesWorkflowState::deleteBranchList, Qt::UniqueConnection);
}

VirtualBronchoscopyCutPlanesWorkflowState::~VirtualBronchoscopyCutPlanesWorkflowState()
{}

QIcon VirtualBronchoscopyCutPlanesWorkflowState::getIcon() const
{
	return QIcon(":/icons/icons/vb_3.svg");
}

void VirtualBronchoscopyCutPlanesWorkflowState::onEntry(QEvent * event)
{
	FraxinusWorkflowState::onEntry(event, false);
	this->addDataToView();
	
	FraxinusVBWidget* FraxinusVBWidgetPtr = this->getVBWidget();
	if(FraxinusVBWidgetPtr)
	{
		StructuresSelectionWidget* structureSelectionWidget = FraxinusVBWidgetPtr->getStructuresSelectionWidget();
		if(structureSelectionWidget)
			structureSelectionWidget->onEntry();
	}

	FraxinusEBUSSimulatorWidget* EBUSSimulatorWidget = FraxinusVBWidgetPtr ? FraxinusVBWidgetPtr->getEBUSSimulatorWidget() : nullptr;
	if(EBUSSimulatorWidget)
	{
		ImagePtr ctImage_copied = this->getCTImageCopied();
		EBUSSimulatorWidget->setCTImage(ctImage_copied);
		this->setTransferfunction2D("2D CT Abdomen", ctImage_copied);
		connect(this, &VirtualBronchoscopyCutPlanesWorkflowState::aboutToExit, EBUSSimulatorWidget, &FraxinusEBUSSimulatorWidget::stopEBUSSimulatorOnWorkflowExitSlot);
	}
	
	QTimer::singleShot(0, this, [=](){this->setVBCutplanesCameraStyle(mFlyThrough3DViewGroupNumber, mSurfaceModel3DViewGroupNumber, m2DViewGroupNumber);});
}

void VirtualBronchoscopyCutPlanesWorkflowState::onExit(QEvent *event)
{
	this->cleanupVBWidget();
	FraxinusWorkflowState::onExit(event);
}

void VirtualBronchoscopyCutPlanesWorkflowState::addDataToView()
{
	ImagePtr ctImage = this->getCTImage();
	ImagePtr ctImage_copied = this->getCTImageCopied();
	MeshPtr routeToTarget = this->getRouteToTarget();
	MeshPtr extendedRouteToTarget = this->getExtendedRouteToTarget();
	MeshPtr airways = mServices->patient()->getData<Mesh>(otAIRWAYS_ENHANCED_COPY);
	if(!airways)
		airways = mServices->patient()->getData<Mesh>(otAIRWAYS);
	PointMetricPtr targetPoint = this->getTargetPoint();
	MeshPtr nodules = mServices->patient()->getData<Mesh>(otNODULES);
	//DistanceMetricPtr distanceToTargetMetric = this->getDistanceToTargetMetric();
	
	InteractiveClipperPtr clipper = this->enableInvertedClipper("Any", true);
	clipper->addData(this->getCTImage());
	
	//assuming layout: LAYOUT_VB_CUT_PLANES
	
	ViewGroupDataPtr viewGroup0_3D = viewService()->getGroup(0);
	this->setTransferfunction3D("Default", ctImage);
	if(ctImage)
		viewGroup0_3D->addData(ctImage->getUid());
	if(airways)
	{
		this->setMeshOpacity(airways, 1.0);
		viewGroup0_3D->addData(airways->getUid());
	}
	if(targetPoint)
		viewGroup0_3D->addData(targetPoint->getUid());
	if(extendedRouteToTarget)
		viewGroup0_3D->addData(extendedRouteToTarget->getUid());
	if(routeToTarget)
		viewGroup0_3D->addData(routeToTarget->getUid());

	ViewGroupDataPtr viewGroup1_2D = viewService()->getGroup(1);
	this->setTransferfunction2D("2D CT Lung", ctImage);
	viewGroup1_2D->getGroup2DZoom()->set(0.4);
	viewGroup1_2D->getGlobal2DZoom()->set(0.4);
	if(ctImage)
		viewGroup1_2D->addData(ctImage->getUid());
	if(targetPoint)
		viewGroup1_2D->addData(targetPoint->getUid());
	if(nodules)
		viewGroup1_2D->addData(nodules->getUid());
	//if(distanceToTargetMetric)
	//	viewGroup0_3D->addData(distanceToTargetMetric->getUid());
	
	ViewGroupDataPtr viewGroup2_3D = viewService()->getGroup(mFlyThrough3DViewGroupNumber);
	this->setTransferfunction3D("3D CT Virtual Bronchoscopy", ctImage_copied);
	this->showFlyThroughAirways(mFlyThrough3DViewGroupNumber);
	if(targetPoint)
		viewGroup2_3D->addData(targetPoint->getUid());
}

bool VirtualBronchoscopyCutPlanesWorkflowState::canEnter() const
{
	PointMetricPtr targetPoint = this->getTargetPoint();
	MeshPtr centerline = mServices->patient()->getData<Mesh>(otAIRWAYS_CENTERLINES);
	MeshPtr routeToTarget = this->getRouteToTarget();
	return targetPoint && centerline && routeToTarget;
}

// --------------------------------------------------------
// --------------------------------------------------------

VirtualBronchoscopyAnyplaneWorkflowState::VirtualBronchoscopyAnyplaneWorkflowState(QState* parent, RegServicesPtr services)
  : FraxinusWorkflowState(parent, "VirtualBronchoscopyAnyplaneUid", "Virtual Bronchoscopy Anyplane", services, false)
  , mFlyThrough3DViewGroupNumber(2)
  , mSurfaceModel3DViewGroupNumber(0)
	, m2DViewGroupNumber(1)
	, m2DViewGroupNumber_2(4)
{
	connect(mServices->session().get(), &SessionStorageService::sessionChanged, this, &VirtualBronchoscopyAnyplaneWorkflowState::deleteBranchList, Qt::UniqueConnection);
}

VirtualBronchoscopyAnyplaneWorkflowState::~VirtualBronchoscopyAnyplaneWorkflowState()
{}

QIcon VirtualBronchoscopyAnyplaneWorkflowState::getIcon() const
{
	return QIcon(":/icons/icons/vb_1.svg");
}

void VirtualBronchoscopyAnyplaneWorkflowState::onEntry(QEvent * event)
{
	FraxinusWorkflowState::onEntry(event, false);
	this->addDataToView();

	FraxinusVBWidget* FraxinusVBWidgetPtr = this->getVBWidget();
	if(FraxinusVBWidgetPtr)
	{
		StructuresSelectionWidget* structureSelectionWidget = FraxinusVBWidgetPtr->getStructuresSelectionWidget();
		if(structureSelectionWidget)
			structureSelectionWidget->onEntry();

		ViewSelectionWidget* viewSelectionWidgetPtr = FraxinusVBWidgetPtr->getViewSelectionWidget();
		if(viewSelectionWidgetPtr)
			viewSelectionWidgetPtr->updateDataOnEntry();

		FraxinusEBUSSimulatorWidget* EBUSSimulatorWidget = FraxinusVBWidgetPtr->getEBUSSimulatorWidget();
		if(EBUSSimulatorWidget)
		{
			ImagePtr ctImage_copied = this->getCTImageCopied();
			EBUSSimulatorWidget->setCTImage(ctImage_copied);
			this->setTransferfunction2D("2D CT Abdomen", ctImage_copied);
			connect(this, &VirtualBronchoscopyAnyplaneWorkflowState::aboutToExit, EBUSSimulatorWidget, &FraxinusEBUSSimulatorWidget::stopEBUSSimulatorOnWorkflowExitSlot);
		}
	}

	//Using a lambda function to send parameters
	QTimer::singleShot(0, this, [=](){this->setAnyplaneCameraStyle(mFlyThrough3DViewGroupNumber, mSurfaceModel3DViewGroupNumber, m2DViewGroupNumber);});
}

void VirtualBronchoscopyAnyplaneWorkflowState::onExit(QEvent * event)
{
	this->cleanupVBWidget();
	FraxinusWorkflowState::onExit(event);
}

void VirtualBronchoscopyAnyplaneWorkflowState::addDataToView()
{
	ImagePtr ctImage = this->getCTImage();
	ImagePtr ctImage_copied = this->getCTImageCopied();
	MeshPtr routeToTarget = this->getRouteToTarget();
	MeshPtr extendedRouteToTarget = this->getExtendedRouteToTarget();
	MeshPtr airways = mServices->patient()->getData<Mesh>(otAIRWAYS_ENHANCED_COPY);
	if(!airways)
		airways = mServices->patient()->getData<Mesh>(otAIRWAYS);
	PointMetricPtr targetPoint = this->getTargetPoint();
	MeshPtr nodules = mServices->patient()->getData<Mesh>(otNODULES);
	//DistanceMetricPtr distanceToTargetMetric = this->getDistanceToTargetMetric();


	ViewGroupDataPtr viewGroup0_3D = viewService()->getGroup(mSurfaceModel3DViewGroupNumber);
	this->setTransferfunction3D("Default", ctImage);
//	if(ctImage)
//		viewGroup0_3D->addData(ctImage->getUid());
	if(airways)
	{
		this->setMeshOpacity(airways, 0.6);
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

	ViewGroupDataPtr viewGroup1_2D = viewService()->getGroup(1);
	viewGroup1_2D->getGroup2DZoom()->set(0.4);
	viewGroup1_2D->getGlobal2DZoom()->set(0.4);

	if(ctImage)
		viewGroup1_2D->addData(ctImage->getUid());
	if(targetPoint)
		viewGroup1_2D->addData(targetPoint->getUid());

	ViewGroupDataPtr viewGroup2_3D = viewService()->getGroup(mFlyThrough3DViewGroupNumber);
	//this->setTransferfunction3D("3D CT Virtual Bronchoscopy", ctImage_copied);
	if(targetPoint)
		viewGroup2_3D->addData(targetPoint->getUid());
	this->showFlyThroughAirways(mFlyThrough3DViewGroupNumber);
	if(nodules)
		viewGroup1_2D->addData(nodules->getUid());

	ViewGroupDataPtr viewGroup4_2D = viewService()->getGroup(m2DViewGroupNumber_2);
	viewGroup1_2D->getGroup2DZoom()->set(1);
	viewGroup1_2D->getGlobal2DZoom()->set(1);
	if(ctImage_copied)
	{
		viewGroup4_2D->addData(ctImage_copied->getUid());
		this->setTransferfunction2D("2D CT Abdomen", ctImage_copied);
	}

}

bool VirtualBronchoscopyAnyplaneWorkflowState::canEnter() const
{
	PointMetricPtr targetPoint = this->getTargetPoint();
	MeshPtr centerline = mServices->patient()->getData<Mesh>(otAIRWAYS_CENTERLINES);
	MeshPtr routeToTarget = this->getRouteToTarget();
	return targetPoint && centerline && routeToTarget;
}

// --------------------------------------------------------
// --------------------------------------------------------

ProcedurePlanningWorkflowState::ProcedurePlanningWorkflowState(QState* parent, RegServicesPtr services) :
	FraxinusWorkflowState(parent, "ProcedurePlanningUid", "Procedure Planning", services, true)
, m3DViewGroupNumber(0)
, m2DViewGroupNumber(1)
{
	
}

ProcedurePlanningWorkflowState::~ProcedurePlanningWorkflowState()
{}

QIcon ProcedurePlanningWorkflowState::getIcon() const
{
	return QIcon(":/icons/icons/lungs.svg");
}

void ProcedurePlanningWorkflowState::onEntry(QEvent * event)
{
	viewService()->setCenterToTool2D(false);
	FraxinusWorkflowState::onEntry(event);
	this->addDataToView();
	std::vector<unsigned int> viewGroupNumbers = {m3DViewGroupNumber, m2DViewGroupNumber};
	this->setupProcedurePlanningWidget(viewGroupNumbers);
	ProcedurePlanningWidget* procedurePlanningWidget = this->getProcedurePlanningWidget();
	if(procedurePlanningWidget)
	{
		StructuresSelectionWidget* structureSelectionWidget = procedurePlanningWidget->getStructuresSelectionWidget();
		if(structureSelectionWidget)
			structureSelectionWidget->onEntry();
	}

	this->setPointPickerIn3Dview(true);
	viewService()->zoomCamera3D(m3DViewGroupNumber, 1);
	triggerMainWindowActionWithObjectName("CenterToImageCenter");
}

void ProcedurePlanningWorkflowState::onExit(QEvent * event)
{
	viewService()->setCenterToTool2D(true);
	this->setPointPickerIn3Dview(false);
	FraxinusWorkflowState::onExit(event);
}

void ProcedurePlanningWorkflowState::addDataToView()
{
	ImagePtr ctImage = this->getCTImage();
	MeshPtr airwaysTubes = mServices->patient()->getData<Mesh>(otAIRWAYS_ENHANCED);
	PointMetricPtr targetPoint = this->getTargetPoint();
	
	ViewGroupDataPtr viewGroup0_3D = viewService()->getGroup(m3DViewGroupNumber);
	this->setTransferfunction3D("Default", ctImage);
	if(targetPoint)
		viewGroup0_3D->addData(targetPoint->getUid());
	if(airwaysTubes)
		viewGroup0_3D->addData(airwaysTubes->getUid());
	
	ViewGroupDataPtr viewGroup1_2D = viewService()->getGroup(m2DViewGroupNumber);
	viewGroup1_2D->getGroup2DZoom()->set(0.4);
	viewGroup1_2D->getGlobal2DZoom()->set(0.4);
	if(ctImage)
		viewGroup1_2D->addData(ctImage->getUid());
}

bool ProcedurePlanningWorkflowState::canEnter() const
{
	return mServices->patient()->isPatientValid();
}

} //namespace cx

