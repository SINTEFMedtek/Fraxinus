/*=========================================================================
This file is part of CustusX, an Image Guided Therapy Application.

Copyright (c) SINTEF Department of Medical Technology.
All rights reserved.

CustusX is released under a BSD 3-Clause license.

See Lisence.txt (https://github.com/SINTEFMedtek/CustusX/blob/master/License.txt) for details.
=========================================================================*/

#include "cxFraxinusSegmentations.h"
#include "cxFraxinusAirwayWalls.h"
#include <memory>
#include <functional>
#include <QLabel>
#include <QFrame>
#include <QProgressBar>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QPushButton>
#include <QMessageBox>
#include <QApplication>
#include <QDockWidget>
#include <QMainWindow>
#include <QScrollArea>
#include <QTimer>
#include <vtkImageBlend.h>
#include <vtkImageData.h>
#include <vtkPolyData.h>
#include <vtkImageShiftScale.h>
#include <boost/math/special_functions/round.hpp>
#include "cxDisplayTimerWidget.h"
#include "cxContourFilter.h"
#include "cxVisServices.h"
#include "cxLogger.h"
#include "cxPatientModelService.h"
#include "cxImage.h"
#include "cxMesh.h"
#include "cxRouteToTargetFilterService.h"
#include "cxGenericScriptFilter.h"
#include "cxDataLocations.h"
#include "cxAirwaysFromCenterline.h"
#include "cxColorVariationFilter.h"
#include "cxRegistrationTransform.h"
#include "cxEnumConversion.h"
#include "cxBinaryThinningImageFilter3DFilter.h"
#include "cxBranchList.h"
#include "cxSessionStorageService.h"

#include "cxElastixParameters.h"
#include "cxElastixExecuter.h"
#include "cxFilePathProperty.h"
#include "cxRegistrationService.h"
#include "cxIslandsFilter.h"
#include "cxMeshesFromLabelsFilter.h"
#include "cxVolumeHelpers.h"
#include "cxFileHelpers.h"
#include "cxLungAlignment.h"

namespace
{
const int kMinAirways      = 7;
const int kMinCenterlines  = 2;
const int kMinLungVessels  = 5;
const int kMinLymphNodes   = 2;
const int kMinHeart        = 4;
const int kMinMediumOrgans = 3;
const int kMinSmallOrgans  = 2;
const int kMinTumors       = 5;
const int kMinLungLobes    = 5;
const int kMinPET          = 5;
const int kPETWaitInterval = 500; ///< ms between the checks that the first PET registration has ended, before the retry
const int kMaxPETWaitTicks = 1200; ///< 10 minutes
}

namespace cx
{

FraxinusSegmentations::FraxinusSegmentations(RegServicesPtr services) :
	mServices(services)
{
	mTimedAlgorithmProgressBar = new cx::TimedAlgorithmProgressBar;
	connect(mServices->session().get(), &SessionStorageService::sessionChanged, this, &FraxinusSegmentations::patientChanged, Qt::UniqueConnection);
}

FraxinusSegmentations::~FraxinusSegmentations()
{
	disconnect(mServices->session().get(), &SessionStorageService::sessionChanged, this, &FraxinusSegmentations::patientChanged);
}

void FraxinusSegmentations::close()
{
	if(!mSegmentationSelectionInput)
		return;
	disconnect(mCheckBoxSelectAll, &QCheckBox::toggled, this, &FraxinusSegmentations::selectAll);
	disconnect(mOKbutton, &QPushButton::clicked, this, &FraxinusSegmentations::imageSelected);
	disconnect(mCancelbutton, &QPushButton::clicked, this, &FraxinusSegmentations::cancel);
	mSegmentationSelectionInput->close();
	mSegmentationSelectionInput = nullptr;
}

void FraxinusSegmentations::patientChanged()
{
	if (mPETWaitTimer)
	{
		mPETWaitTimer->stop(); // A pending PET retry belongs to the previous patient
	}

	if(!mServices->session()->isValid())
		return;

	mBranchList.reset();
	this->resetProcessedFlags();
}

void FraxinusSegmentations::resetProcessedFlags()
{
	mAirwaysProcessed = false;
	mLungVesselsProcessed = false;
	mLungLobesProcessed = false;
	mNodulesProcessed = false;
	mTumorsProcessed = false;
	mLymphNodesProcessed = false;
	mHeartProcessed = false;
	mMediumOrgansProcessed = false;
	mSmallOrgansProcessed = false;
}

ImagePtr FraxinusSegmentations::findAndLabelThoraxCT() const
{
	std::map<QString, ImagePtr> images = mServices->patient()->getDataOfType<Image>();
	std::map<QString, ImagePtr>::iterator it = images.begin();
	ImagePtr image;
	for( ; it != images.end(); ++it)
	{
		if(		 !it->first.contains("_copy")
				&& !it->first.contains(airwaysFilterGetNameSuffixAirways())
				&& !it->first.contains(airwaysFilterGetNameSuffixLungs())
				&& !(it->second->getOrganType() == otLUNGS)
				&& !(it->second->getOrganType() == otAIRWAYS)
				&& ((it->second->getModality() == imCT) || (it->second->getModality() == imUNKNOWN) || (it->second->getModality() == imCOUNT))
				&& !((it->second->getImageType() == istPET) || (it->second->getImageType() == istPET_CT))
			 )
		{
			image = it->second;
			image->setModality(imCT);
			image->setImageType(istTHORAX_CT);
			break;
		}
	}
	return image;
}

BranchListPtr FraxinusSegmentations::getBranchList()
{
	return mBranchList;
}

void FraxinusSegmentations::createSelectSegmentationBox()
{
	if(mActiveTimerWidget) // check that segmentation is not already running
		return;
	if(!mSegmentationSelectionInput)
		mSegmentationSelectionInput = new QDialog();
	mSegmentationSelectionInput->setWindowTitle(tr("Select structures for segmentation"));
	mSegmentationSelectionInput->setWindowFlags(Qt::WindowStaysOnTopHint);
	
	updateSelectSegmentationBox();

	connect(mCheckBoxSelectAll, &QCheckBox::toggled, this, &FraxinusSegmentations::selectAll);
	
	if(!mOKbutton)
		mOKbutton = new QPushButton(tr("&OK"));
	if(!mCancelbutton)
		mCancelbutton = new QPushButton(tr("&Cancel"));
	
	connect(mOKbutton, &QPushButton::clicked, this, &FraxinusSegmentations::imageSelected);
	connect(mCancelbutton, &QPushButton::clicked, this, &FraxinusSegmentations::cancel);
	
	QVBoxLayout* checkBoxLayout = new QVBoxLayout;
	for (LUNG_STRUCTURES key : {lsAIRWAYS, lsLYMPH_NODES, lsHEART, lsMEDIUM_ORGANS, lsSMALL_ORGANS, lsTUMOR, lsPULMONARY_ARTERIES_VEINS, lsLOBE})
		if (QCheckBox* cb = mCheckBoxes.value(key, nullptr))
			checkBoxLayout->addWidget(cb);
	checkBoxLayout->addWidget(mCheckBoxSelectAll);
	
	QGridLayout* mainLayout = new QGridLayout;
	mainLayout->setSizeConstraint(QLayout::SetFixedSize);
	mainLayout->addLayout(checkBoxLayout, 0, 0);
	mainLayout->addWidget(mCancelbutton, 1, 1);
	mainLayout->addWidget(mOKbutton, 1, 2);
	
	mSegmentationSelectionInput->setLayout(mainLayout);
	mSegmentationSelectionInput->show();
	mSegmentationSelectionInput->activateWindow();
}

void FraxinusSegmentations::updateSelectSegmentationBox()
{
	std::function<void(LUNG_STRUCTURES, const QString&, int, bool, const QString&)> setupCheckBox = [&](LUNG_STRUCTURES key, const QString& label, int kMin, bool isDone,
	                          const QString& tooltip) {
		QCheckBox*& cb = mCheckBoxes[key];
		if (!cb)
		{
			cb = new QCheckBox();
			if (!tooltip.isEmpty())
				cb->setToolTip(tooltip);
		}
		if (isDone)
		{
			cb->setText(label + ": Completed");
			cb->setDisabled(true);
		}
		else
		{
			cb->setText(QString("%1 (~%2 min)").arg(label).arg(kMin));
			cb->setDisabled(false);
		}
	};

	// Airways is always disabled (mandatory) and tracks its checked state
	QCheckBox*& cbAirways = mCheckBoxes[lsAIRWAYS];
	if (!cbAirways)
		cbAirways = new QCheckBox();
	bool airwaysDone = bool(mServices->patient()->getData<Mesh>(otAIRWAYS_CENTERLINES)) || mAirwaysProcessed;
	cbAirways->setText(airwaysDone ? "Airways, Lungs: Completed"
	                               : QString("Airways, Lungs (~%1 min)").arg(kMinAirways));
	cbAirways->setChecked(!airwaysDone);
	cbAirways->setDisabled(true);

	setupCheckBox(lsLYMPH_NODES,   "Lymph Nodes",             kMinLymphNodes,   bool(mServices->patient()->getData<Mesh>(otLYMPH_NODES))  || mLymphNodesProcessed,   QString());
	setupCheckBox(lsHEART,         "Heart",                    kMinHeart,        bool(mServices->patient()->getData<Mesh>(otHEART))        || mHeartProcessed,       QString());
	setupCheckBox(lsMEDIUM_ORGANS, "Vena Cava, Aorta, Spine", kMinMediumOrgans, bool(mServices->patient()->getData<Mesh>(otSPINE))        || mMediumOrgansProcessed, QString());
	setupCheckBox(lsSMALL_ORGANS,  "Small Mediastinal Organs", kMinSmallOrgans,  bool(mServices->patient()->getData<Mesh>(otESOPHAGUS))    || mSmallOrgansProcessed,
	              "Subcarinal Artery, Esophagus, Brachiocephalic Veins, Azygos");
	setupCheckBox(lsTUMOR,         "Tumors",                   kMinTumors,       bool(mServices->patient()->getData<Mesh>(otTUMOR))        || mTumorsProcessed,       QString());
	setupCheckBox(lsPULMONARY_ARTERIES_VEINS, "Pulmonary Arteries and Veins", kMinLungVessels, bool(mServices->patient()->getData<Mesh>(otPULMONARY_ARTERIES)) || mLungVesselsProcessed,
	              "Pulmonary Arteries, Pulmonary Veins");
	setupCheckBox(lsLOBE,          "Lung Lobes",               kMinLungLobes,    bool(mServices->patient()->getData<Mesh>(otLOBE_LUL))     || mLungLobesProcessed,    QString());

	if (!mCheckBoxSelectAll)
		mCheckBoxSelectAll = new QCheckBox();
	mCheckBoxSelectAll->setText("Select all");
}

void FraxinusSegmentations::selectAll(bool checked)
{
	for (QCheckBox* cb : mCheckBoxes)
		if (cb && cb->isEnabled())
			cb->setChecked(checked);
}

void FraxinusSegmentations::imageSelected()
{
	std::function<bool(LUNG_STRUCTURES)> isChecked = [this](LUNG_STRUCTURES key) {
		QCheckBox* cb = mCheckBoxes.value(key, nullptr);
		return cb && cb->isChecked();
	};
	mSegmentAirways      = isChecked(lsAIRWAYS);
	mSegmentLungVessels  = isChecked(lsPULMONARY_ARTERIES_VEINS);
	mSegmentLungLobes    = isChecked(lsLOBE);
	mSegmentLymphNodes   = isChecked(lsLYMPH_NODES);
	mSegmentHeart        = isChecked(lsHEART);
	mSegmentMediumOrgans = isChecked(lsMEDIUM_ORGANS);
	mSegmentSmallOrgans  = isChecked(lsSMALL_ORGANS);
	mSegmentTumors       = isChecked(lsTUMOR);
	mRegisterPET = mServices->patient()->getImage(imCT, istPET_CT)
	        && mServices->patient()->getImage(imPET, istPET)
	        && !mServices->patient()->getImage(imPET, istPET_REGISTERED);
	this->close();

	this->createProcessingInfo();

	ImagePtr imageCopy = mServices->patient()->getImage(imCT, istCOPY);

	if(mRegisterPET)
		this->performPETCTregistration();
	else
		this->performPythonSegmentation(imageCopy);
}

void FraxinusSegmentations::cancel()
{
	this->close();
}

void FraxinusSegmentations::startSegmentationWithOptions(
        bool airways, bool lymphNodes, bool heart,
        bool mediumOrgans, bool smallOrgans, bool tumors,
        bool lungVessels, bool lungLobes)
{
	if(mActiveTimerWidget)
		return;

	mSegmentAirways = airways;
	mSegmentLymphNodes = lymphNodes;
	mSegmentHeart = heart;
	mSegmentMediumOrgans = mediumOrgans;
	mSegmentSmallOrgans = smallOrgans;
	mSegmentTumors = tumors;
	mSegmentLungVessels = lungVessels;
	mSegmentLungLobes = lungLobes;
	mRegisterPET = mServices->patient()->getImage(imCT, istPET_CT)
	        && mServices->patient()->getImage(imPET, istPET)
	        && !mServices->patient()->getImage(imPET, istPET_REGISTERED);

	this->createProcessingInfo();

	ImagePtr imageCopy = mServices->patient()->getImage(imCT, istCOPY);
	if(mRegisterPET)
		this->performPETCTregistration();
	else
		this->performPythonSegmentation(imageCopy);
}

void FraxinusSegmentations::setProcessingInfoParentWidget(QWidget* container)
{
	mProcessingInfoParentWidget = container;
}

void FraxinusSegmentations::createProcessingInfo()
{
	resetProcessingInfoState();
	QGridLayout* layout = buildProcessingInfoLayout();
	showProcessingInfoLayout(layout);
}

void FraxinusSegmentations::resetProcessingInfoState()
{
	if (!mProcessingInfoParentWidget)
		return;
	QLayout* oldLayout = mProcessingInfoParentWidget->layout();
	if (!oldLayout)
		return;

	mProgressBars.clear();
	for (DisplayTimerWidget* t : mTimerWidgets)
		if (t && !t->parent())
			delete t;
	mTimerWidgets.clear();
	mActiveTimerWidget = nullptr;
	mCurrentRaidionicsBar = nullptr;
	mRaidionicsInInference = false;
	mPipelineCurrentStep = 1;
	mPipelineTotalSteps = 1;
	if (mCenterlineProgressTimer)
	{
		mCenterlineProgressTimer->stop();
		delete mCenterlineProgressTimer;
		mCenterlineProgressTimer = nullptr;
	}
	mCenterlineProgressTicks = 0;
	if (mPETProgressTimer)
	{
		mPETProgressTimer->stop();
		delete mPETProgressTimer;
		mPETProgressTimer = nullptr;
	}
	mPETProgressTicks = 0;
	if (mPETWaitTimer)
	{
		mPETWaitTimer->stop();
	}
	QLayoutItem* item;
	while ((item = oldLayout->takeAt(0)) != nullptr)
	{
		delete item->widget();
		delete item;
	}
	delete oldLayout;
}

QGridLayout* FraxinusSegmentations::buildProcessingInfoLayout()
{
	QGridLayout* gridLayout = new QGridLayout;
	gridLayout->setColumnMinimumWidth(0, 200);
	gridLayout->setColumnMinimumWidth(1, 200);

	std::function<QProgressBar*()> makeProgressBar = []() {
		QProgressBar* bar = new QProgressBar(nullptr);
		bar->setRange(0, 100);
		bar->setValue(0);
		return bar;
	};

	std::function<DisplayTimerWidget*()> makeTimerWidget = []() {
		DisplayTimerWidget* timer = new DisplayTimerWidget(nullptr);
		timer->setFontSize(3);
		timer->setFixedWidth(80);
		return timer;
	};

	int totalMinutes = 0;
	int row = 0;
	bool raidionicsTimerPlaced = false;

	std::function<void(DisplayTimerWidget*, int)> addRaidionicsTimer = [&](DisplayTimerWidget* timer, int layoutRow) {
		if (!raidionicsTimerPlaced)
		{
			gridLayout->addWidget(timer, layoutRow, 2);
			raidionicsTimerPlaced = true;
		}
	};

	std::function<void(LUNG_STRUCTURES, const QString&, int, bool, bool)> addRow = [&](LUNG_STRUCTURES key, const QString& label, int kMin, bool isRaidionics, bool isDone) {
		QProgressBar* bar = mProgressBars[key] = makeProgressBar();
		DisplayTimerWidget* timer = mTimerWidgets[key] = makeTimerWidget();
		gridLayout->addWidget(new QLabel(label + ":"), row, 0, Qt::AlignRight);
		gridLayout->addWidget(bar, row, 1);
		if (isRaidionics)
			addRaidionicsTimer(timer, row);
		else
			gridLayout->addWidget(timer, row, 2);
		if (isDone) { timer->stop(); bar->setValue(100); }
		if (kMin > 0) totalMinutes += kMin;
		row++;
	};

	if (mSegmentAirways)
	{
		bool done = bool(mServices->patient()->getData<Mesh>(otAIRWAYS_CENTERLINES));
		addRow(lsAIRWAYS,     "Airways, Lungs",     kMinAirways, true,  done);
		addRow(lsCENTERLINES, "Airways centerlines", 0,           false, done);
	}
	if (mSegmentLungVessels)
		addRow(lsPULMONARY_ARTERIES_VEINS, "Pulmonary arteries and veins", kMinLungVessels, false, bool(mServices->patient()->getData<Mesh>(otPULMONARY_ARTERIES)));
	if (mSegmentLymphNodes)
		addRow(lsLYMPH_NODES,    "Lymph Nodes",               kMinLymphNodes,   true,  bool(mServices->patient()->getData<Mesh>(otLYMPH_NODES)));
	if (mSegmentHeart)
		addRow(lsHEART,          "Heart",                      kMinHeart,        true,  bool(mServices->patient()->getData<Mesh>(otHEART)));
	if (mSegmentMediumOrgans)
		addRow(lsMEDIUM_ORGANS,  "Vena Cava, Aorta, Spine",   kMinMediumOrgans, true,  bool(mServices->patient()->getData<Mesh>(otSPINE)));
	if (mSegmentSmallOrgans)
		addRow(lsSMALL_ORGANS,   "Small Mediastinal Organs",   kMinSmallOrgans,  true,  bool(mServices->patient()->getData<Mesh>(otESOPHAGUS)));
	if (mSegmentTumors)
	{
		bool done = bool(mServices->patient()->getData<Mesh>(otTUMOR));
		addRow(lsNODULES, "Small Tumors", 0,          false, done);
		addRow(lsTUMOR,   "Large Tumors", kMinTumors, true,  done);
	}
	if (mSegmentLungLobes)
		addRow(lsLOBE,           "Lung Lobes",                 kMinLungLobes,    false, bool(mServices->patient()->getData<Mesh>(otLOBE_LUL)));
	if (mRegisterPET)
		addRow(lsPET_REGISTERED, "PET",                        kMinPET,          false, bool(mServices->patient()->getImage(imPET, istPET_REGISTERED)));

	if (row > 0)
	{
		QFrame* separator = new QFrame;
		separator->setFrameShape(QFrame::HLine);
		separator->setFrameShadow(QFrame::Sunken);
		gridLayout->addWidget(separator, row, 0, 1, 3);
		row++;
		QLabel* totalLabel = new QLabel(QString("Estimated total: ~%1 min").arg(totalMinutes));
		gridLayout->addWidget(totalLabel, row, 0, 1, 3, Qt::AlignRight);
	}

	return gridLayout;
}

void FraxinusSegmentations::showProcessingInfoLayout(QGridLayout* layout)
{
	if (mProcessingInfoParentWidget)
	{
		mProcessingInfoParentWidget->setLayout(layout);
		mProcessingInfoParentWidget->setVisible(true);
		QTimer::singleShot(0, mProcessingInfoParentWidget, [this](){
			QMainWindow* mw = nullptr;
			for (QWidget* w : qApp->topLevelWidgets())
			{
				if (w->objectName() == "main_window")
				{
					mw = qobject_cast<QMainWindow*>(w);
					break;
				}
			}
			if (!mw) return;
			QDockWidget* dock = mw->findChild<QDockWidget*>("new_load_patient_widgetDockWidget");
			if (!dock) return;
			// The dock content is a QScrollArea wrapping the NewLoadPatientWidget.
			// sizeHint() reports the current (narrow) size because setWidgetResizable(true)
			// resizes the content to fit the dock. Use minimumSizeHint() on the actual
			// content widget instead, which is computed from layout constraints.
			QScrollArea* scroller = qobject_cast<QScrollArea*>(dock->widget());
			if (!scroller || !scroller->widget()) return;
			int neededWidth = scroller->widget()->minimumSizeHint().width()
			                  + dock->contentsMargins().left()
			                  + dock->contentsMargins().right();
			if (neededWidth > dock->width())
				mw->resizeDocks({dock}, {neededWidth}, Qt::Horizontal);
		});
	}
	else
	{
		mSegmentationProcessingInfo = new QDialog();
		mSegmentationProcessingInfo->setWindowTitle(tr("Segmentation status"));
		mSegmentationProcessingInfo->setWindowFlags(Qt::WindowStaysOnTopHint);
		mSegmentationProcessingInfo->setLayout(layout);
		mSegmentationProcessingInfo->show();
		mSegmentationProcessingInfo->activateWindow();
	}
}

void FraxinusSegmentations::showProcessingInfoFinished()
{
	mSegmentationFinishedInfo = new QDialog();
	mSegmentationFinishedInfo->setWindowTitle(tr("Finished"));
	mSegmentationFinishedInfo->setWindowFlags( (Qt::WindowStaysOnTopHint | Qt::CustomizeWindowHint | Qt::WindowTitleHint) & ~Qt::WindowCloseButtonHint );
	QVBoxLayout *layout = new QVBoxLayout();
	QLabel* label = new QLabel("Segmentation completed");
	layout->addWidget(label);
	if(!mOKbuttonProcessingFinished)
		mOKbuttonProcessingFinished = new QPushButton(tr("OK"));
	layout->addWidget(mOKbuttonProcessingFinished);
	mSegmentationFinishedInfo->setLayout(layout);
	mSegmentationFinishedInfo->show();
	mSegmentationFinishedInfo->activateWindow();

	connect(mOKbuttonProcessingFinished, &QPushButton::clicked, this, &FraxinusSegmentations::closeSegmentationInfo);
}

void FraxinusSegmentations::closeSegmentationInfo()
{
	disconnect(mOKbuttonProcessingFinished, &QPushButton::clicked, this, &FraxinusSegmentations::closeSegmentationInfo);
	emit segmentationFinished();
	if (mSegmentationProcessingInfo)
	{
		mSegmentationProcessingInfo->close();
		mSegmentationProcessingInfo = nullptr;
	}
	mSegmentationFinishedInfo->close();
	mSegmentationFinishedInfo = nullptr;
}

void FraxinusSegmentations::performPythonSegmentation(ImagePtr image)
{
	if(!image)
		return;

	if(mServices->patient()->getData<Mesh>(otPULMONARY_ARTERIES))
		mLungVesselsProcessed = true;
	if(mServices->patient()->getData<Mesh>(otLOBE_LUL))
		mLungLobesProcessed = true;
	if(mServices->patient()->getData<Mesh>(otTUMOR))
		mNodulesProcessed = true;

	if ((!mSegmentLungLobes   || mLungLobesProcessed)  &&
	    (!mSegmentLungVessels || mLungVesselsProcessed) &&
	    (!mSegmentTumors      || mNodulesProcessed))
	{
		this->performMLSegmentation(image);
		return;
	}

	VisServicesPtr services = std::static_pointer_cast<VisServices>(mServices);

	GenericScriptFilterPtr scriptFilter = GenericScriptFilterPtr(new GenericScriptFilter(services));
	std::vector <cx::SelectDataStringPropertyBasePtr> input = scriptFilter->getInputTypes();
	scriptFilter->getOutputTypes();
	scriptFilter->getOptions();

	if(!mLungLobesProcessed && mSegmentLungLobes)
	{
		mActiveTimerWidget = mTimerWidgets.value(lsLOBE, nullptr);
		if(mActiveTimerWidget)
			mActiveTimerWidget->start();
		scriptFilter->setParameterFilePath(DataLocations::getFilterScriptsPath() + "python_LungLobes.ini");
		mCurrentSegmentationType = lsLOBE;
		mLungLobesProcessed = true;
		input[0]->setValue(image->getUid());
	}
	else if(!mLungVesselsProcessed && mSegmentLungVessels)
	{
		mActiveTimerWidget = mTimerWidgets.value(lsPULMONARY_ARTERIES_VEINS, nullptr);
		if(mActiveTimerWidget)
			mActiveTimerWidget->start();
		scriptFilter->setParameterFilePath(DataLocations::getFilterScriptsPath() + "python_LungVessels.ini");
		mCurrentSegmentationType = lsPULMONARY_ARTERIES_VEINS;
		mLungVesselsProcessed = true;
		input[0]->setValue(image->getUid());
	}
	else if(!mNodulesProcessed && mSegmentTumors)
	{
		mActiveTimerWidget = mTimerWidgets.value(lsNODULES, nullptr);
		if(mActiveTimerWidget)
			mActiveTimerWidget->start();
		scriptFilter->setParameterFilePath(DataLocations::getFilterScriptsPath() + "python_Nodules.ini");
		mCurrentSegmentationType = lsNODULES;
		mNodulesProcessed = true;
		input[0]->setValue(image->getUid());
	}
	else
		return;

	mCurrentFilter = scriptFilter;
	mCurrentScriptFilter = scriptFilter;
	this->runPythonFilterSlot();
}

QStringList FraxinusSegmentations::getRaidionicsOutputClasses(bool startTimers)
{
	QStringList retval;

	if(mSegmentAirways && !mServices->patient()->getData<Mesh>(otAIRWAYS_CENTERLINES) && !mAirwaysProcessed)
	{
		mActiveTimerWidget = mTimerWidgets.value(lsAIRWAYS, nullptr);
		retval << enum2string(otAIRWAYS);
		if(startTimers && mActiveTimerWidget)
			mActiveTimerWidget->start();
	}
	if(mSegmentLymphNodes && !mServices->patient()->getData<Mesh>(otLYMPH_NODES) && !mLymphNodesProcessed)
	{
		retval << enum2string(otLYMPH_NODES);
		if(startTimers)
			if (DisplayTimerWidget* t = mTimerWidgets.value(lsLYMPH_NODES, nullptr))
				t->start();
	}
	if(mSegmentTumors && !mServices->patient()->getData<Mesh>(otTUMOR) && !mTumorsProcessed)
	{
		retval << enum2string(otTUMOR);
		if(startTimers)
			if (DisplayTimerWidget* t = mTimerWidgets.value(lsTUMOR, nullptr))
				t->start();
	}

	//Multiple targets, will be expanded in Raidionics::createTargetList()
	if(mSegmentHeart && !mServices->patient()->getData<Mesh>(otHEART)&& !mHeartProcessed)
	{
		retval << enum2string(lmPULMSYST_HEART);
		if(startTimers)
			if (DisplayTimerWidget* t = mTimerWidgets.value(lsHEART, nullptr))
				t->start();
	}
	if(mSegmentMediumOrgans && !mServices->patient()->getData<Mesh>(otVENA_CAVA) && !mMediumOrgansProcessed)
	{
		retval << enum2string(lmMEDIUM_ORGANS_MEDIASTINUM);
		if(startTimers)
			if (DisplayTimerWidget* t = mTimerWidgets.value(lsMEDIUM_ORGANS, nullptr))
				t->start();
	}
	if(mSegmentSmallOrgans && !mServices->patient()->getData<Mesh>(otAZYGOS)&& !mSmallOrgansProcessed)
	{
		retval << enum2string(lmSMALL_ORGANS_MEDIASTINUM);
		if(startTimers)
			if (DisplayTimerWidget* t = mTimerWidgets.value(lsSMALL_ORGANS, nullptr))
				t->start();
	}
	if(!retval.isEmpty())
		retval.prepend(enum2string(otLUNGS));//always include lungs first as it is needed as a mask for all segmentations

	return retval;
}

bool FraxinusSegmentations::runRaidionics(GenericScriptFilterPtr scriptFilter)
{
	removeNonemptyDirRecursively(DataLocations::getCachePath() + "/Raidionics_temp/");
	QStringList outputClasses = getRaidionicsOutputClasses();
	if(outputClasses.isEmpty())
		return false;
	scriptFilter->setParameterFilePath(DataLocations::getFilterScriptsPath() + "raidionics_LungAll.ini");
	scriptFilter->setOutputClasses(outputClasses);
	mCurrentSegmentationType = lsAIRWAYS;

	return true;
}

void FraxinusSegmentations::performMLSegmentation(ImagePtr image)
{
	if(!image)
		return;
	
	VisServicesPtr services = std::static_pointer_cast<VisServices>(mServices);
	//dialog.show();
	
	GenericScriptFilterPtr scriptFilter = GenericScriptFilterPtr(new GenericScriptFilter(services));
	std::vector <cx::SelectDataStringPropertyBasePtr> input = scriptFilter->getInputTypes();
	scriptFilter->getOutputTypes();
	scriptFilter->getOptions();

	if(!runRaidionics(scriptFilter))
	{
		mActiveTimerWidget = nullptr;
		mCurrentSegmentationType = lsUNKNOWN;
		this->showProcessingInfoFinished();
		return;
	}
	
	input[0]->setValue(image->getUid());
	mCurrentFilter = scriptFilter;
	mCurrentScriptFilter = scriptFilter;
	this->runMLFilterSlot();
}

void FraxinusSegmentations::performPETCTregistration()
{
	if(mServices->patient()->getImage(imPET, istPET_REGISTERED))
	{
		ImagePtr CTimageCopy = mServices->patient()->getImage(imCT, istCOPY);
		this->performPythonSegmentation(CTimageCopy);
		return;
	}

	ImagePtr CTimageCopy = mServices->patient()->getImage(imCT, istCOPY);
	ImagePtr PET_CTimage = mServices->patient()->getImage(imCT, istPET_CT);

	mActiveTimerWidget = mTimerWidgets.value(lsPET_REGISTERED, nullptr);
	if(mActiveTimerWidget)
		mActiveTimerWidget->start();

	mPETProgressTicks = 0;
	if (mPETProgressTimer)
	{
		mPETProgressTimer->stop();
		delete mPETProgressTimer;
	}
	mPETProgressTimer = new QTimer();
	connect(mPETProgressTimer, &QTimer::timeout, this, &FraxinusSegmentations::PETProgressTick);
	mPETProgressTimer->start(1000); //updates progressbar every second

	//NB: Elastix creates (modified) copies of PETimage and PET_CTimage
	//Setting Image Type to istPET_REGISTERED for new PET volume in ElastixManager::addNonlinearData()

	ImagePtr PETimage = mServices->patient()->getImage(imPET, istPET);
	this->placeUnderThoraxCT(PET_CTimage, PETimage, CTimageCopy);
	mPETCTUid = PET_CTimage ? PET_CTimage->getUid() : QString();
	mPETUid = PETimage ? PETimage->getUid() : QString();
	mPETRegistrationRetried = false;
	mFirstPETRun = PETRun();
	mSecondPETRun = PETRun();
	this->startPETRegistration(true);
}

/** Uses the uids of the PET CT and PET, as their deformed copies get the same image type. */
void FraxinusSegmentations::startPETRegistration(bool fromLungs)
{
	mServices->registration()->setFixedData(mServices->patient()->getImage(imCT, istCOPY));
	mServices->registration()->setMovingData(mServices->patient()->getData(mPETCTUid));
	this->setElastixParameters();
	mElastixManager->getExecuter()->setStartFromLungs(fromLungs);
	this->getCurrentPETRun().start = QDateTime::currentDateTime();
	this->runElastixSlot();
}

std::map<QString, QString> FraxinusSegmentations::getParents() const
{
	std::map<QString, DataPtr> all = mServices->patient()->getDatas();
	std::map<QString, QString> retval;
	for (std::map<QString, DataPtr>::iterator iter = all.begin(); iter != all.end(); ++iter)
	{
		retval[iter->first] = iter->second->getParentSpace();
	}
	return retval;
}

void FraxinusSegmentations::placeUnderThoraxCT(ImagePtr petCt, ImagePtr pet, ImagePtr thoraxCt)
{
	std::map<QString, DataPtr> all = mServices->patient()->getDatas();
	std::map<QString, QString> parents = this->getParents();
	std::map<QString, QString> changes = findPetRegistrationParents(parents, petCt ? petCt->getUid() : QString(), pet ? pet->getUid() : QString(), thoraxCt ? thoraxCt->getUid() : QString());
	std::vector<std::pair<QString, QString> > detachFirst;
	for (std::map<QString, QString>::iterator iter = changes.begin(); iter != changes.end(); ++iter)
	{
		if (iter->second.isEmpty())
		{
			detachFirst.push_back(*iter);
		}
	}
	for (std::map<QString, QString>::iterator iter = changes.begin(); iter != changes.end(); ++iter)
	{
		if (!iter->second.isEmpty())
		{
			detachFirst.push_back(*iter);
		}
	}
	for (const std::pair<QString, QString>& change : detachFirst)
	{
		std::map<QString, DataPtr>::iterator data = all.find(change.first);
		if (data != all.end())
		{
			data->second->get_rMd_History()->setParentSpace(change.second);
		}
	}
}

std::map<QString, QString> FraxinusSegmentations::findPetRegistrationParents(std::map<QString, QString> parents, QString petCt, QString pet, QString thoraxCt)
{
	std::map<QString, QString> retval;
	QStringList petUids = QStringList() << petCt << pet;
	bool hasPetCt = !petCt.isEmpty() && parents.count(petCt);
	QString uid = thoraxCt;
	for (unsigned step = 0; hasPetCt && parents.count(uid) && (step < parents.size()) && parents.count(parents[uid]); ++step)
	{
		if (petUids.contains(parents[uid]) || ElastixManager::isDescendant(parents, parents[uid], petCt))
		{
			parents[uid] = "";
			retval[uid] = "";
		}
		else
		{
			uid = parents[uid];
		}
	}
	if (hasPetCt && parents.count(uid) && !petUids.contains(uid) && !ElastixManager::isDescendant(parents, uid, petCt))
	{
		retval[petCt] = uid;
	}
	return retval;
}

void FraxinusSegmentations::setElastixParameters()
{
	ImagePtr PETimage = mServices->patient()->getData<Image>(mPETUid);
	ImagePtr PET_CTimage = mServices->patient()->getData<Image>(mPETCTUid);
	if (PETimage)
	{
		PETimage->get_rMd_History()->setParentSpace(PET_CTimage ? PET_CTimage->getUid() : QString());
	}

	mElastixManager = ElastixManagerPtr(new ElastixManager(mServices));
	mElastixManager->getExecuter()->setStartFromLungs(true);

	ElastixParametersPtr elastixParameters = mElastixManager->getParameters();
	elastixParameters->setDeformImage(PETimage ? PETimage->getUid() : QString());

	elastixParameters->getActiveParameterFile0()->setValue("elastix/par/p_Rigid.txt");
	elastixParameters->getActiveParameterFile1()->setValue("elastix/par/p_BSpline.txt");
	elastixParameters->getActiveParameterFile2()->setValue("elastix/par/p_BSpline.txt");
}

void FraxinusSegmentations::runElastixSlot()
{
	mTimedAlgorithmProgressBar->attach(mElastixManager->getExecuter());
	connect(mElastixManager->getExecuter().get(), &TimedBaseAlgorithm::finished, this, &FraxinusSegmentations::elastixFinishedSlot);
	mElastixManager->execute();
}

void FraxinusSegmentations::PETProgressTick()
{
	int pauseAtPercentage = 90;
	QProgressBar* bar = getProgressBar(lsPET_REGISTERED);
	if (!bar)
		return;
	++mPETProgressTicks;
	bar->setValue(std::min(pauseAtPercentage, (int)(mPETProgressTicks * pauseAtPercentage / (kMinPET * 60.0))));
}

/** Runs after ElastixManager has registered the PET CT and added its deformed copy, as ElastixManager is connected first. */
void FraxinusSegmentations::elastixFinishedSlot()
{
	mTimedAlgorithmProgressBar->detach(mElastixManager->getExecuter());
	disconnect(mElastixManager->getExecuter().get(), &TimedBaseAlgorithm::finished, this, &FraxinusSegmentations::elastixFinishedSlot);

	this->measurePETRegistration(&this->getCurrentPETRun());
	if (mPETRegistrationRetried)
	{
		this->decideBetweenPETRegistrations();
	}
	else
	{
		bool fromLungs = mElastixManager->getExecuter()->getStartedFromLungs();
		PET_CHECK check = evaluatePETRegistration(mFirstPETRun.measured, mFirstPETRun.overlap, fromLungs, false);
		if (check == pcRETRY)
		{
			this->waitForPETRegistrationToEnd([this]() { this->startSecondPETRegistration(); });
		}
		else
		{
			this->finishPETRegistration(check == pcOK);
		}
	}
}

FraxinusSegmentations::PET_CHECK FraxinusSegmentations::evaluatePETRegistration(bool measured, double overlap, bool startedFromLungs, bool retried)
{
	PET_CHECK retval = pcOK;
	bool poor = !measured || (overlap < LungAlignment::mMinRegisteredOverlap);
	if (poor && startedFromLungs && !retried)
	{
		retval = pcRETRY;
	}
	else if (poor)
	{
		retval = pcNOT_VERIFIED;
	}
	return retval;
}

bool FraxinusSegmentations::keepSecondPETRegistration(bool firstMeasured, double firstOverlap, bool secondMeasured, double secondOverlap)
{
	return secondMeasured && (!firstMeasured || (secondOverlap > firstOverlap));
}

FraxinusSegmentations::PETRun& FraxinusSegmentations::getCurrentPETRun()
{
	return mPETRegistrationRetried ? mSecondPETRun : mFirstPETRun;
}

QString FraxinusSegmentations::describeOverlap(const PETRun& run)
{
	return run.measured ? QString("%1%").arg(100 * run.overlap, 0, 'f', 0) : QString("not measured");
}

void FraxinusSegmentations::measurePETRegistration(PETRun* run)
{
	ImagePtr thoraxCt = mServices->patient()->getImage(imCT, istCOPY);
	ImagePtr registeredPetCt = mElastixManager->getLastNonlinearImage();
	if (registeredPetCt)
	{
		run->copies << registeredPetCt->getUid();
	}
	LungAlignment::Overlap overlap = LungAlignment::getOverlap(thoraxCt, registeredPetCt);
	run->measured = overlap.measured;
	run->overlap = overlap.getShare();
	report(QString("PET registration: the lungs of the PET CT and the thorax CT overlap %1 (at least %2% expected), after a start with the %3")
		   .arg(describeOverlap(*run)).arg(100 * LungAlignment::mMinRegisteredOverlap, 0, 'f', 0)
		   .arg(mElastixManager->getExecuter()->getStartedFromLungs() ? "lungs matched" : "volume centers matched"));
}

/** Adds the deformed PET, made by Transformix after the PET CT copy, to the copies of the run. */
void FraxinusSegmentations::addLastPETCopy(PETRun* run)
{
	ImagePtr last = mElastixManager->getLastNonlinearImage();
	if (last && !run->copies.contains(last->getUid()))
	{
		run->copies << last->getUid();
	}
}

/** Calls then when Elastix and Transformix have ended.
 *  Transformix starts before this wait, and the PET is moved within 200 ms after it ends, also when it fails,
 *  so two checks in a row without a running process are enough.
 */
void FraxinusSegmentations::waitForPETRegistrationToEnd(std::function<void()> then)
{
	if (!mPETWaitTimer)
	{
		mPETWaitTimer = new QTimer(this);
		connect(mPETWaitTimer, &QTimer::timeout, this, &FraxinusSegmentations::PETWaitTick);
	}
	mAfterPETWait = then;
	mPETWaitTicks = 0;
	mPETIdleTicks = 0;
	mPETWaitTimer->start(kPETWaitInterval);
}

void FraxinusSegmentations::PETWaitTick()
{
	++mPETWaitTicks;
	mPETIdleTicks = mElastixManager->getExecuter()->isRunning() ? 0 : mPETIdleTicks + 1;
	bool done = mPETIdleTicks >= 2;
	bool timedOut = mPETWaitTicks > kMaxPETWaitTicks;
	if (done || timedOut)
	{
		mPETWaitTimer->stop();
	}
	if (done)
	{
		mAfterPETWait();
	}
	else if (timedOut)
	{
		this->finishPETRegistration(false);
	}
}

/** The first result is kept, so it can be used if the second is worse. */
void FraxinusSegmentations::startSecondPETRegistration()
{
	this->addLastPETCopy(&mFirstPETRun);
	mPETRegistrationRetried = true;
	reportWarning(QString("PET registration: the lungs of the PET CT and the thorax CT overlap %1 after a start with the lungs matched. "
						  "Registering again, starting with the volume centers matched").arg(describeOverlap(mFirstPETRun)));
	this->startPETRegistration(false);
}

void FraxinusSegmentations::decideBetweenPETRegistrations()
{
	if (keepSecondPETRegistration(mFirstPETRun.measured, mFirstPETRun.overlap, mSecondPETRun.measured, mSecondPETRun.overlap))
	{
		this->removeCopies(mFirstPETRun.copies);
		report(QString("PET registration: kept the second result (overlap %1), started with the volume centers matched, as the first overlapped %2")
			   .arg(describeOverlap(mSecondPETRun), describeOverlap(mFirstPETRun)));
		this->finishPETRegistration(evaluatePETRegistration(mSecondPETRun.measured, mSecondPETRun.overlap, false, true) == pcOK);
	}
	else
	{
		this->waitForPETRegistrationToEnd([this]() { this->keepFirstPETRegistration(); });
	}
}

void FraxinusSegmentations::keepFirstPETRegistration()
{
	this->addLastPETCopy(&mSecondPETRun);
	this->undoPETRegistration(mSecondPETRun);
	reportWarning(QString("PET registration: kept the first result (overlap %1), started with the lungs matched, as the second, started with the volume centers matched, overlapped %2")
				  .arg(describeOverlap(mFirstPETRun), describeOverlap(mSecondPETRun)));
	this->finishPETRegistration(evaluatePETRegistration(mFirstPETRun.measured, mFirstPETRun.overlap, false, true) == pcOK);
}

void FraxinusSegmentations::removeCopies(const QStringList& uids)
{
	for (const QString& uid : uids)
	{
		if (mServices->patient()->getData(uid))
		{
			mServices->patient()->removeData(uid);
		}
	}
}

/** Removes the copies made by the run, and the registrations of the PET CT, the PET and the data below them since the start of the run. */
void FraxinusSegmentations::undoPETRegistration(const PETRun& run)
{
	this->removeCopies(run.copies);
	std::map<QString, DataPtr> all = mServices->patient()->getDatas();
	std::map<QString, QString> parents = this->getParents();
	for (std::map<QString, DataPtr>::iterator iter = all.begin(); iter != all.end(); ++iter)
	{
		bool belowPetCt = !mPETCTUid.isEmpty() && ElastixManager::isDescendant(parents, iter->first, mPETCTUid);
		bool belowPet = !mPETUid.isEmpty() && ElastixManager::isDescendant(parents, iter->first, mPETUid);
		if (belowPetCt || belowPet)
		{
			iter->second->get_rMd_History()->removeNewerThan(run.start);
		}
	}
}

void FraxinusSegmentations::finishPETRegistration(bool verified)
{
	if (mPETProgressTimer)
	{
		mPETProgressTimer->stop();
		delete mPETProgressTimer;
		mPETProgressTimer = nullptr;
	}
	QProgressBar* bar = getProgressBar(lsPET_REGISTERED);
	if (bar)
	{
		bar->setValue(100);
		bar->setFormat(verified ? QString("%p%") : QString("Check the registration"));
		bar->setToolTip(verified ? QString() : QString("The lungs of the PET CT and the thorax CT overlap too little after the registration. Check the PET before using it."));
	}
	if (DisplayTimerWidget* t = mTimerWidgets.value(lsPET_REGISTERED, nullptr))
	{
		t->stop();
	}
	if (!verified)
	{
		reportWarning("PET registration could not be verified: the lungs of the PET CT and the thorax CT overlap too little, or could not be compared. Check the PET before using it.");
	}
	this->performPythonSegmentation(mServices->patient()->getImage(imCT, istCOPY));
}

void FraxinusSegmentations::runPythonFilterSlot()
{
	if (!mCurrentFilter)
		return;

	if (mThread)
	{
		reportWarning(QString("Last operation on %1 is not finished. Could not start filtering.").arg(mThread->getFilter()->getName()));
		return;
	}
	mThread.reset(new FilterTimedAlgorithm(mCurrentFilter));
	connect(mThread.get(), SIGNAL(finished()), this, SLOT(pythonFinishedSlot()));
	mTimedAlgorithmProgressBar->attach(mThread);

	if (mCurrentScriptFilter)
		connect(mCurrentScriptFilter.get(), &GenericScriptFilter::scriptOutput,
		        this, &FraxinusSegmentations::onScriptOutput,
		        Qt::ConnectionType(Qt::QueuedConnection | Qt::UniqueConnection));

	mThread->execute();
}

void FraxinusSegmentations::runMLFilterSlot()
{
	if (!mCurrentFilter)
		return;
	if (mThread)
	{
		reportWarning(QString("Last operation on %1 is not finished. Could not start filtering.").arg(mThread->getFilter()->getName()));
		return;
	}
	mThread.reset(new FilterTimedAlgorithm(mCurrentFilter));
	connect(mThread.get(), SIGNAL(finished()), this, SLOT(MLFinishedSlot1()));
	mTimedAlgorithmProgressBar->attach(mThread);

	if (mCurrentScriptFilter)
		connect(mCurrentScriptFilter.get(), &GenericScriptFilter::scriptOutput,
		        this, &FraxinusSegmentations::onScriptOutput,
		        Qt::ConnectionType(Qt::QueuedConnection | Qt::UniqueConnection));

	mThread->execute();
}

void FraxinusSegmentations::pythonFinishedSlot()
{
	mTimedAlgorithmProgressBar->detach(mThread);
	disconnect(mThread.get(), SIGNAL(finished()), this, SLOT(pythonFinishedSlot()));
	mThread.reset();

	if (mCurrentScriptFilter)
	{
		disconnect(mCurrentScriptFilter.get(), &GenericScriptFilter::scriptOutput,
		           this, &FraxinusSegmentations::onScriptOutput);
		QProgressBar* bar = getProgressBar(mCurrentSegmentationType);
		if (bar)
		{
			if (bar->maximum() == 0)
				bar->setRange(0, 100);
			bar->setValue(100);
		}
	}

	this->checkIfSegmentationSucceeded();

	if(mCurrentSegmentationType == lsLOBE && (mSegmentLungVessels || mSegmentTumors))
		this->performPythonSegmentation(mServices->patient()->getImage(imCT, istCOPY));
	else if(mCurrentSegmentationType == lsPULMONARY_ARTERIES_VEINS && mSegmentTumors)
		this->performPythonSegmentation(this->mServices->patient()->getImage(imCT, istCOPY));
	else
		this->performMLSegmentation(mServices->patient()->getImage(imCT, istCOPY));
}

void FraxinusSegmentations::MLFinishedSlot1()
{
	disconnect(mThread.get(), SIGNAL(finished()), this, SLOT(MLFinishedSlot1()));
	if(mCurrentSegmentationType == lsAIRWAYS && !mServices->patient()->getData<Mesh>(otAIRWAYS_CENTERLINES))
	{
		connect(this, SIGNAL(centerlineReady()), this, SLOT(postProcessAirwaysSlot()));
		connect(this, SIGNAL(postProcessAirwaysFinished()), this, SLOT(MLFinishedSlot2()));
		connect(this, SIGNAL(centerlineGenerationFailed()), this, SLOT(MLFinishedSlot2()));
		this->generateCenterline();
	}
	else
		this->MLFinishedSlot2();
}

void FraxinusSegmentations::MLFinishedSlot2()
{
	disconnect(this, SIGNAL(postProcessAirwaysFinished()), this, SLOT(MLFinishedSlot2()));
	disconnect(this, SIGNAL(centerlineGenerationFailed()), this, SLOT(MLFinishedSlot2()));

	if (mCurrentScriptFilter)
		disconnect(mCurrentScriptFilter.get(), &GenericScriptFilter::scriptOutput,
		           this, &FraxinusSegmentations::onScriptOutput);

	mCurrentRaidionicsBar = nullptr;
	mRaidionicsInInference = false;

	for (LUNG_STRUCTURES key : {lsAIRWAYS, lsLYMPH_NODES, lsHEART, lsMEDIUM_ORGANS, lsSMALL_ORGANS, lsTUMOR})
		if (QProgressBar* bar = getProgressBar(key))
		{
			if (bar->maximum() == 0)
				bar->setRange(0, 100);
			bar->setValue(100);
		}

	if (mCenterlineProgressTimer)
	{
		mCenterlineProgressTimer->stop();
		delete mCenterlineProgressTimer;
		mCenterlineProgressTimer = nullptr;
	}
	if (QProgressBar* bar = getProgressBar(lsCENTERLINES))
		bar->setValue(100);
	if (DisplayTimerWidget* t = mTimerWidgets.value(lsCENTERLINES, nullptr))
		t->stop();

	if(mSegmentTumors)
		this->postProcessTumors();

	mTimedAlgorithmProgressBar->detach(mThread);
	mThread.reset();
	//dialog.hide();
	if(mActiveTimerWidget)
		mActiveTimerWidget->stop();

	this->checkIfSegmentationSucceeded();

	if(mSegmentTumors && mTumorsProcessed && mNodulesProcessed)
		deleteTumorsAndNodulesVolumes();

	this->performMLSegmentation(mServices->patient()->getImage(imCT, istCOPY));

}

void FraxinusSegmentations::deleteTumorsAndNodulesVolumes()
{
	ImagePtr tumorsVolume = mServices->patient()->getData<Image>(otTUMOR);
	ImagePtr nodulesVolume = mServices->patient()->getData<Image>(otNODULES);
	if(tumorsVolume)
		mServices->patient()->removeData(tumorsVolume->getUid());
	if(nodulesVolume)
		mServices->patient()->removeData(nodulesVolume->getUid());
}

void FraxinusSegmentations::postProcessAirwaysSlot()
{
	disconnect(this, SIGNAL(centerlineReady()), this, SLOT(postProcessAirwaysSlot()));

	AirwaysFromCenterlinePtr airwaysFromCLPtr = AirwaysFromCenterlinePtr(new AirwaysFromCenterline());
	ImagePtr CTimage = mServices->patient()->getImage(imCT, istTHORAX_CT);
	MeshPtr rawCenterline = mServices->patient()->getData<Mesh>(otCENTERLINES);
	ImagePtr airwaysVolume = mServices->patient()->getData<Image>(otAIRWAYS);
	if(!CTimage || !rawCenterline || !airwaysVolume)
	{
		emit postProcessAirwaysFinished();
		return;
	}

	airwaysFromCLPtr->processCenterline(rawCenterline);
	airwaysFromCLPtr->setSegmentedVolume(airwaysVolume->getBaseVtkImageData(), airwaysVolume->get_rMd());

	mBranchList = airwaysFromCLPtr->getBranchList();

	mBranchList->setRadius(airwaysVolume);

	// Create mesh object from the airway walls
	QString uidMesh = CTimage->getUid() + airwaysFilterGetNameSuffixAirways() + airwaysFilterGetNameSuffixTubes();
	QString nameMesh = CTimage->getName() + airwaysFilterGetNameSuffixAirways() + airwaysFilterGetNameSuffixTubes();
	MeshPtr airwayWalls = mServices->patient()->createSpecificData<Mesh>(uidMesh, nameMesh);
	airwayWalls->setColor(QColor(253, 173, 136, 255));
	vtkPolyDataPtr vtkPolyDataAirwayWalls_d = airwaysFromCLPtr->generateTubes(0, true);
	airwayWalls->setVtkPolyData(vtkPolyDataAirwayWalls_d);
	airwayWalls->get_rMd_History()->setParentSpace(rawCenterline->getUid());
	airwayWalls->get_rMd_History()->setRegistration(airwaysVolume->get_rMd());
	setMeshNameAndType(airwayWalls, otAIRWAYS_ENHANCED);

	//Apply color varition
	VisServicesPtr visServices = std::static_pointer_cast<VisServices>(mServices);
	ColorVariationFilterPtr coloringFilter = ColorVariationFilterPtr(new ColorVariationFilter(visServices));
	double globaleVariance = 50.0;
	double localeVariance = 5.0;
	int smoothingIterations = 5;
	//NB: New object for airwayWalls
	airwayWalls = coloringFilter->execute(airwayWalls, globaleVariance, localeVariance, smoothingIterations);
	setMeshNameAndType(airwayWalls, otAIRWAYS_ENHANCED);

	//create copied airways
	QString uidAirwayWallsCopy = airwayWalls->getUid() + airwaysFilterGetNameSuffixCopy();
	QString nameAirwayWallsCopy = airwayWalls->getUid() + airwaysFilterGetNameSuffixCopy();
	MeshPtr airwayWallsCopy = mServices->patient()->createSpecificData<Mesh>(uidAirwayWallsCopy, nameAirwayWallsCopy);
	airwayWallsCopy->setVtkPolyData(airwayWalls->getVtkPolyData());
	airwayWallsCopy->setColor(airwayWalls->getColor());
	airwayWallsCopy->get_rMd_History()->setParentSpace(airwayWalls->getUid());
	airwayWallsCopy->get_rMd_History()->setRegistration(airwayWalls->get_rMd());
	setMeshNameAndType(airwayWallsCopy, otAIRWAYS_ENHANCED_COPY);
	mServices->patient()->insertData(airwayWallsCopy, true);

	// The airway walls with cartilage rings are made from the new airway walls in the background, by DetailedAirwayWallsBuilder
	FraxinusAirwayWalls::removeDetailedAirwayWalls(mServices->patient());

	//insert filtered centerline from airwaysFromCenterline
	QString uidCenterline = CTimage->getUid() + airwaysFilterGetNameSuffixAirways() + airwaysFilterGetNameSuffixTubes() + airwaysFilterGetNameSuffixCenterline();
	QString nameCenterline = CTimage->getName() + airwaysFilterGetNameSuffixAirways() + airwaysFilterGetNameSuffixTubes() + airwaysFilterGetNameSuffixCenterline();
	MeshPtr centerline = mServices->patient()->createSpecificData<Mesh>(uidCenterline, nameCenterline);

	vtkPolyDataPtr vtkPolyDataCenterline_r = airwaysFromCLPtr->getVTKPoints();
	centerline->setVtkPolyData(vtkPolyDataCenterline_r);
	vtkPolyDataPtr vtkPolyDataCenterline_d = centerline->getTransformedPolyDataCopy(rawCenterline->get_rMd().inverse());
	centerline->setVtkPolyData(vtkPolyDataCenterline_d);
	centerline->get_rMd_History()->setParentSpace(rawCenterline->getUid());
	centerline->get_rMd_History()->setRegistration(rawCenterline->get_rMd());
	setMeshNameAndType(centerline, otAIRWAYS_CENTERLINES);
	mServices->patient()->insertData(centerline);

	ImagePtr lungsVolume = mServices->patient()->getData<Image>(otLUNGS);
	if(lungsVolume)
		mServices->patient()->removeData(lungsVolume->getUid());
//	if(airwaysVolume) // do not remove, needed for airway radius calculation at Fraxinus restart
//		mServices->patient()->removeData(airwaysVolume->getUid());

	emit postProcessAirwaysFinished();
}


void FraxinusSegmentations::postProcessTumors()
{
	ImagePtr tumorsVolume = mServices->patient()->getData<Image>(otTUMOR);
	ImagePtr nodulesVolume = mServices->patient()->getData<Image>(otNODULES);

	vtkImageDataPtr combinedVtkImage = mergeTumorVolumes(tumorsVolume, nodulesVolume);

	if(!combinedVtkImage)
		return;

	setDeepModified(combinedVtkImage);

	ImagePtr baseImage = mServices->patient()->getImage(imCT, istCOPY);
	if(!baseImage)
		return;

	VisServicesPtr visServices = std::static_pointer_cast<VisServices>(mServices);
	IslandsFilterPtr islandsFilter = IslandsFilterPtr(new IslandsFilter(visServices));
	QString uid = baseImage->getUid() + "_Tumors_Islands%1";
	QString name = baseImage->getName()+" Tumors Islands%1";
	ImagePtr labeledImage = islandsFilter->execute(baseImage, combinedVtkImage, uid, name, 10);
	if(!labeledImage)
		return;

	std::vector<double> tumorSizes =  islandsFilter->getIslandSizes();

	MeshesFromLabelsFilterPtr meshesFromLabelsFilter = MeshesFromLabelsFilterPtr(new MeshesFromLabelsFilter(visServices));
	std::vector<vtkPolyDataPtr> rawResult = meshesFromLabelsFilter->execute(
				labeledImage->getBaseVtkImageData(),  //input
				labeledImage->getMin()+1,  //startLabel
				labeledImage->getMax(),  //endLabel
				false,  //reduceResolution
				true,  //smoothing
				true,  //preserveTopology
				0.99,  //preservedecimationTopology
				15,  //numberOfIterations
				0.03);  //passBand

	std::vector<MeshPtr> tumorMeshes = meshesFromLabelsFilter->postProcess(visServices, rawResult, labeledImage, QColor(255,255,0,255), false);
	std::vector<QString> lobeNames = getLobeOfTumors(tumorMeshes);
	setNumberAndSizeToTumorVolumes(tumorMeshes, tumorSizes, lobeNames);

	if(labeledImage)
		mServices->patient()->removeData(labeledImage->getUid());

//	std::vector<ORGAN_TYPE> lobeTypes = {otLOBE_LUL, otLOBE_LLL, otLOBE_RUL, otLOBE_RML, otLOBE_RLL};
//	for(int i=0; i<lobeTypes.size(); i++)
//	{
//		ImagePtr lobeImage = mServices->patient()->getData<Image>(lobeTypes[i]);
//		if (lobeImage)
//			mServices->patient()->removeData(lobeImage->getUid());
//	}
}

std::vector<QString> FraxinusSegmentations::getLobeOfTumors(std::vector<MeshPtr> tumorMeshes)
{

	std::vector<QString> lobeNames;

		if(tumorMeshes.empty())
			return lobeNames;

	std::vector<Vector3D> centerOfTumorsVector_r;
	for(int i=0; i<tumorMeshes.size(); i++)
	{
		vtkPolyDataPtr vtkPolyDataTumor =  tumorMeshes[i]->getVtkPolyData();
		Vector3D centerOfTumor_d(vtkPolyDataTumor->GetCenter());
		Transform3D rMd = tumorMeshes[i]->get_rMd();
		Vector3D centerOfTumor_r(centerOfTumor_d(0)+rMd(0,3), centerOfTumor_d(1)+rMd(1,3), centerOfTumor_d(2)+rMd(2,3));
		centerOfTumorsVector_r.push_back(centerOfTumor_r);
	}

	lobeNames = getLobeNameFromPositions(centerOfTumorsVector_r, mServices);

	return lobeNames;
}

std::vector<QString> FraxinusSegmentations::getLobeNameFromPositions(std::vector<Vector3D> positions_r, CoreServicesPtr services)
{
	std::vector<QString> lobeNames;

	std::vector<ORGAN_TYPE> lobeTypes = {otLOBE_LUL, otLOBE_LLL, otLOBE_RUL, otLOBE_RML, otLOBE_RLL};
	std::vector<ImagePtr> lobesImage;
	for(int i=0; i<lobeTypes.size(); i++)
		lobesImage.push_back(services->patient()->getData<Image>(lobeTypes[i]));

	if(lobesImage.empty())
		return lobeNames;

	std::vector<vtkImageDataPtr> lobesVtkImage;
	for(int i=0; i<lobesImage.size(); i++)
		if(lobesImage[i])
			lobesVtkImage.push_back(shiftVtkScalarToUnsignedShort(lobesImage[i]->getBaseVtkImageData()));

	for(int i=0; i<positions_r.size(); i++)
	{
		for(int j=0; j<lobesVtkImage.size(); j++)
		{
			int* dim = lobesVtkImage[j]->GetDimensions();
			double* spacing = lobesVtkImage[j]->GetSpacing();
			Transform3D rMd  = lobesImage[j]->get_rMd();

			int x = (int) boost::math::round((positions_r[i](0) - rMd(0,3)) / spacing[0]);
			int y = (int) boost::math::round((positions_r[i](1) - rMd(1,3)) / spacing[1]);
			int z = (int) boost::math::round((positions_r[i](2) - rMd(2,3)) / spacing[2]);

			if(x<0 || y<0 || z<0 || x>=dim[0] || y>=dim[1] || z>=dim[2])
				continue;

			unsigned short* dataPtrImage = static_cast<unsigned short*>(lobesVtkImage[j]->GetScalarPointer(x,y,z));
			if(dataPtrImage[0] > 0)
			{
				lobeNames.push_back(enum2string(lobeTypes[j]));
				goto endOfLoop;
			}
		}
		lobeNames.push_back("");
		endOfLoop:;
	}

	return lobeNames;
}

vtkImageDataPtr FraxinusSegmentations::mergeTumorVolumes(ImagePtr tumorsVolume, ImagePtr nodulesVolume)
{
	vtkImageDataPtr combinedVtkImage = vtkImageDataPtr::New();
	if(tumorsVolume && nodulesVolume)
		combinedVtkImage =  mergeBinaryImages(tumorsVolume->getBaseVtkImageData(), nodulesVolume->getBaseVtkImageData());
	else if(tumorsVolume)
		combinedVtkImage->DeepCopy(tumorsVolume->getBaseVtkImageData());
	else if(nodulesVolume)
		combinedVtkImage->DeepCopy(nodulesVolume->getBaseVtkImageData());
	else
		combinedVtkImage = vtkImageDataPtr();

	return combinedVtkImage;
}

void FraxinusSegmentations::setNumberAndSizeToTumorVolumes(std::vector<MeshPtr> tumorMeshes, std::vector<double> tumorSizes, std::vector<QString> lobeNames)
{
	for(int i=0; i<tumorMeshes.size(); i++)
	{
		this->setMeshNameAndType(tumorMeshes[i], otTUMOR);
		QString nameWithNumber = tumorMeshes[i]->getName() + QString(" ") + QString::number(i+1);
		if(lobeNames.size()>i)
			nameWithNumber.append(QString(" ") + lobeNames[i]);
		if(tumorSizes.size()>i)
		{
			tumorMeshes[i]->setVolumeSizeMl(tumorSizes[i]);
			QString nameWithNumberAndVolumeSize = nameWithNumber + QString(":  %1 ml").arg(tumorSizes[i], 0, 'f', 2);
			tumorMeshes[i]->setName(nameWithNumberAndVolumeSize);
		}
		else
			tumorMeshes[i]->setName(nameWithNumber);
	}
}

void FraxinusSegmentations::generateCenterline()
{//using BinaryThinningImageFilter3DFilter
	VisServicesPtr visServices = std::static_pointer_cast<VisServices>(mServices);
	mBinaryThinningImageFilter3DFilter.reset(new BinaryThinningImageFilter3DFilter(visServices));
	std::vector<SelectDataStringPropertyBasePtr> input = mBinaryThinningImageFilter3DFilter->getInputTypes();
	mBinaryThinningImageFilter3DFilter->getOutputTypes(); //Needed to create output types
	mBinaryThinningImageFilter3DFilter->getOptions();
	ImagePtr airwaysVolume = mServices->patient()->getData<Image>(otAIRWAYS);
	if(!airwaysVolume)
	{
		CX_LOG_WARNING() << "In FraxinusSegmentations::generateCenterline airways volume not found.";
		emit centerlineGenerationFailed();
		return;
	}
	input[0]->setValue(airwaysVolume->getUid());

	for (LUNG_STRUCTURES key : {lsAIRWAYS, lsLYMPH_NODES, lsHEART, lsMEDIUM_ORGANS, lsSMALL_ORGANS, lsTUMOR})
		if (QProgressBar* bar = getProgressBar(key))
		{
			bar->setRange(0, 100);
			bar->setValue(100);
		}
	for (LUNG_STRUCTURES key : {lsAIRWAYS, lsLYMPH_NODES, lsHEART, lsMEDIUM_ORGANS, lsSMALL_ORGANS, lsTUMOR})
		if (DisplayTimerWidget* t = mTimerWidgets.value(key, nullptr))
			t->stop();

	if (QProgressBar* clBar = getProgressBar(lsCENTERLINES))
	{
		mCenterlineProgressTicks = 0;
		if (mCenterlineProgressTimer)
		{
			mCenterlineProgressTimer->stop();
			delete mCenterlineProgressTimer;
		}
		mCenterlineProgressTimer = new QTimer();
		connect(mCenterlineProgressTimer, &QTimer::timeout, this, &FraxinusSegmentations::centerlineProgressTick);
		mCenterlineProgressTimer->start(1000); //updates progressbar every second
		Q_UNUSED(clBar)
		if (DisplayTimerWidget* t = mTimerWidgets.value(lsCENTERLINES, nullptr))
			t->start();
	}

	mCenterlineThread.reset(new FilterTimedAlgorithm(mBinaryThinningImageFilter3DFilter));
	connect(mCenterlineThread.get(), SIGNAL(finished()), this, SLOT(centerlineFinishedSlot()));
	mCenterlineThread->execute();
}

void FraxinusSegmentations::centerlineProgressTick()
{
	int pauseAtPercentage = 90;
	QProgressBar* bar = getProgressBar(lsCENTERLINES);
	if (!bar)
		return;
	++mCenterlineProgressTicks;
	bar->setValue(std::min(pauseAtPercentage, (int)(mCenterlineProgressTicks * pauseAtPercentage / (kMinCenterlines * 60.0))));
}

void FraxinusSegmentations::centerlineFinishedSlot()
{
	disconnect(mCenterlineThread.get(), SIGNAL(finished()), this, SLOT(centerlineFinishedSlot()));
	mCenterlineThread.reset();

	std::vector<SelectDataStringPropertyBasePtr> output = mBinaryThinningImageFilter3DFilter->getOutputTypes();

	if(!output[0])
	{
		emit centerlineGenerationFailed();
		CX_LOG_WARNING() << "In FraxinusSegmentations::generateCenterline BinaryThinningImageFilter3DFilter failed.";
		return;
	}

	MeshPtr centerline = mServices->patient()->getData<Mesh>(output[0]->getValue());
	setMeshNameAndType(centerline, otCENTERLINES);
	centerline->setColor(QColor(255,255,0,255));

	emit centerlineReady();

	return;
}

void FraxinusSegmentations::checkIfSegmentationSucceeded()
{
	if(mCurrentSegmentationType == lsAIRWAYS)
	{//Running Raidionics. Need to handle all meshes and timers
		// Not stopping timer before centerlines are created
		if(mSegmentAirways)
		{
			mAirwaysProcessed = true;
			setMeshNameAndStopTimer(otAIRWAYS);
			setMeshName(otLUNGS);
		}
		if(mSegmentLymphNodes)
		{
			mLymphNodesProcessed = true;
			setMeshNameAndStopTimer(otLYMPH_NODES);
		}
			if(mSegmentHeart)
		{
				mHeartProcessed = true;
			stopTimer(otHEART);
			setMeshName(otHEART);
		}
		if(mSegmentMediumOrgans)
		{
			mMediumOrgansProcessed = true;
			stopTimer(otSPINE);
			setMeshName(otAORTIC_ARCH);
			setMeshName(otDESCENDING_AORTA);
			setMeshName(otASCENDING_AORTA);
			setMeshName(otSPINE);
			setMeshName(otVENA_CAVA);
		}
		if(mSegmentSmallOrgans)
		{
			mSmallOrgansProcessed = true;
			stopTimer(otESOPHAGUS);
			setMeshName(otESOPHAGUS);
			setMeshName(otSUBCLAVIAN_ARTERY);
			setMeshName(otBRACHIO_CEPHALIC_VEINS);
			setMeshName(otAZYGOS);
		}
		if(mSegmentTumors)
		{
			mTumorsProcessed = true;
			stopTimer(otTUMOR, true);

		}
	}
	else if(mCurrentSegmentationType == lsNODULES)
	{
		mNodulesProcessed = true;
		stopTimer(otNODULES, true);
	}
	else if(mCurrentSegmentationType == lsPULMONARY_ARTERIES_VEINS)
	{
		mLungVesselsProcessed = true;
		stopTimer(otPULMONARY_ARTERIES);
		setMeshName(otPULMONARY_ARTERIES);
		setMeshName(otPULMONARY_VEINS);
	}
	else if(mCurrentSegmentationType == lsLOBE)
	{
		mLungLobesProcessed = true;
		stopTimer(otLOBE_LUL);
		setMeshName(otLOBE_LUL);
		setMeshName(otLOBE_LLL);
		setMeshName(otLOBE_RUL);
		setMeshName(otLOBE_RML);
		setMeshName(otLOBE_RLL);
	}


	mServices->patient()->autoSave();
}


void FraxinusSegmentations::setMeshNameAndStopTimer(ORGAN_TYPE target)
{
	stopTimer(target);
	setMeshName(target);
}

void FraxinusSegmentations::setMeshNameAndType(MeshPtr mesh, ORGAN_TYPE target)
{
		mesh->setOrganType(target);
		mesh->setName(convertToReadableString(target));
}

//Needs to be called after patient()->insertData to work
void FraxinusSegmentations::setMeshName(ORGAN_TYPE target)
{
	MeshPtr mesh = mServices->patient()->getData<Mesh>(target);
	if(mesh)
		this->setMeshNameAndType(mesh, target);
	else
		CX_LOG_WARNING() << "FraxinusSegmentations::setMeshName: Found no segmentation for: " << enum2string(target);
}

void FraxinusSegmentations::stopTimer(ORGAN_TYPE target, bool checkVolume)
{
	bool succeeded = false;
	if(checkVolume)
	{
		if(mServices->patient()->getData<Image>(target))
			succeeded = true;
	}
	else if(mServices->patient()->getData<Mesh>(target))
			succeeded = true;

	DisplayTimerWidget* timer = this->getTimer(target);
	if(timer)
	{
		if(succeeded)
			timer->stop();
		else
			timer->failed();
	}
}

DisplayTimerWidget* FraxinusSegmentations::getTimer(ORGAN_TYPE target)
{
	LUNG_STRUCTURES key = lsUNKNOWN;
	switch(target)
	{
	case otAIRWAYS:
		key = lsAIRWAYS; break;
	case otLYMPH_NODES:
		key = lsLYMPH_NODES; break;
	case otHEART:
		key = lsHEART; break;
	case otVENA_CAVA:
	case otAORTIC_ARCH:
	case otASCENDING_AORTA:
	case otDESCENDING_AORTA:
	case otSPINE:
		key = lsMEDIUM_ORGANS; break;
	case otBRACHIO_CEPHALIC_VEINS:
	case otSUBCLAVIAN_ARTERY:
	case otAZYGOS:
	case otESOPHAGUS:
		key = lsSMALL_ORGANS; break;
	case otTUMOR:
		key = lsTUMOR; break;
	case otNODULES:
		key = lsNODULES; break;
	case otPULMONARY_ARTERIES:
	case otPULMONARY_VEINS:
		key = lsPULMONARY_ARTERIES_VEINS; break;
	case otLOBE_LUL:
	case otLOBE_LLL:
	case otLOBE_RUL:
	case otLOBE_RML:
	case otLOBE_RLL:
		key = lsLOBE; break;
	default:
		break;
	}
	return mTimerWidgets.value(key, nullptr);
}

QProgressBar* FraxinusSegmentations::getProgressBar(LUNG_STRUCTURES type)
{
	if (mProgressBars.contains(type))
		return mProgressBars.value(type);
	// Aliases for organ subtypes sharing a progress bar
	switch (type)
	{
	case lsLUNG:            return mProgressBars.value(lsAIRWAYS, nullptr);
	case lsVENA_CAVA:
	case lsAORTA:
	case lsSPINE:           return mProgressBars.value(lsMEDIUM_ORGANS, nullptr);
	case lsVENA_AZYGOS:
	case lsSUBCLAVIAN_ARTERY:
	case lsESOPHAGUS:       return mProgressBars.value(lsSMALL_ORGANS, nullptr);
	default:                return nullptr;
	}
}

QProgressBar* FraxinusSegmentations::getRaidionicsBarForLine(const QString& line)
{
	if (line.contains("Tumor"))
		return getProgressBar(lsTUMOR);
	if (line.contains("Lymph"))
		return getProgressBar(lsLYMPH_NODES);
	if (line.contains("Respiratory") || line.contains("Pulmonary") || line.contains("Heart"))
		return getProgressBar(lsHEART);
	if (line.contains("Large organ") || line.contains("Vena") || line.contains("Aorta") || line.contains("Spine"))
		return getProgressBar(lsMEDIUM_ORGANS);
	if (line.contains("Small organ") || line.contains("Esophagus"))
		return getProgressBar(lsSMALL_ORGANS);
	if (line.contains("Lungs") || line.contains("Airway"))
		return getProgressBar(lsAIRWAYS);
	return nullptr;
}

int FraxinusSegmentations::scaledPipelineValue(int val) const
{
	if (mPipelineTotalSteps <= 1)
		return val;
	return ((mPipelineCurrentStep - 1) * 100 + val) / mPipelineTotalSteps;
}

void FraxinusSegmentations::onScriptOutput(const QString& line)
{
	// Raidionics pipeline-level progress: "LOG: Pipeline - <name> - Begin/End (N/M)"
	if (line.contains("LOG: Pipeline -") && (line.contains("- Begin") || line.contains("- End")))
	{
		bool isBegin = line.contains("- Begin");
		if (isBegin)
		{
			// Parse (N/M) to track which pipeline step we are in
			int lastParen = line.lastIndexOf('(');
			if (lastParen >= 0)
			{
				QString inner = line.mid(lastParen + 1);
				int closeParen = inner.indexOf(')');
				if (closeParen >= 0)
				{
					QStringList parts = inner.left(closeParen).split('/');
					if (parts.size() == 2)
					{
						bool ok1, ok2;
						int n = parts[0].toInt(&ok1);
						int m = parts[1].toInt(&ok2);
						if (ok1 && ok2 && m > 0)
						{
							mPipelineCurrentStep = n;
							mPipelineTotalSteps = m;
						}
					}
				}
			}

			mCurrentRaidionicsBar = getRaidionicsBarForLine(line);
			mRaidionicsInInference = false;
			if (mCurrentRaidionicsBar)
			{
				if (mCurrentRaidionicsBar->maximum() == 0)
					mCurrentRaidionicsBar->setRange(0, 100);
				mCurrentRaidionicsBar->setValue(scaledPipelineValue(5));
			}
		}
		else
		{
			if (mCurrentRaidionicsBar)
				mCurrentRaidionicsBar->setValue(scaledPipelineValue(100));
			mCurrentRaidionicsBar = nullptr;
			mRaidionicsInInference = false;
		}
	}
	// Raidionics segmentation sub-step: "LOG: Segmentation - <step> - Begin/End (K/4)"
	else if (line.contains("LOG: Segmentation -") && (line.contains("- Begin") || line.contains("- End")))
	{
		if (!mCurrentRaidionicsBar)
			return;
		bool isBegin = line.contains("- Begin");
		int val = 0;
		if (line.contains("Preprocessing"))
			val = isBegin ? 5 : 15;
		else if (line.contains("Inference"))
		{
			mRaidionicsInInference = isBegin;
			val = isBegin ? 15 : 75;
		}
		else if (line.contains("Reconstruction"))
			val = isBegin ? 75 : 90;
		else if (line.contains("Data dump"))
			val = isBegin ? 90 : 98;
		if (val > 0)
		{
			if (mCurrentRaidionicsBar->maximum() == 0)
				mCurrentRaidionicsBar->setRange(0, 100);
			mCurrentRaidionicsBar->setValue(scaledPipelineValue(val));
		}
	}
	// tqdm inside Raidionics Inference sub-step
	else if (line.contains("%|") && mRaidionicsInInference && mCurrentRaidionicsBar)
	{
		bool ok;
		int within_pct = line.split("%").first().trimmed().toInt(&ok);
		if (ok)
		{
			int overall = 15 + 60 * within_pct / 100;  // 15–75
			if (mCurrentRaidionicsBar->maximum() == 0)
				mCurrentRaidionicsBar->setRange(0, 100);
			mCurrentRaidionicsBar->setValue(scaledPipelineValue(overall));
		}
	}
	// TotalSegmentator PROGRESS: markers
	else if (line.startsWith("PROGRESS:"))
	{
		bool ok;
		int val = line.mid(9).trimmed().toInt(&ok);
		if (ok)
		{
			QProgressBar* bar = getProgressBar(mCurrentSegmentationType);
			if (bar)
			{
				if (val < 0)
				{
					bar->setRange(0, 0);
				}
				else
				{
					if (bar->maximum() == 0)
						bar->setRange(0, 100);
					bar->setValue(val);
				}
			}
		}
	}
}

}//cx
