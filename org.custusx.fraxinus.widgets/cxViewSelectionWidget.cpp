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

#include "cxViewSelectionWidget.h"
#include <memory>
#include <QButtonGroup>
#include <QRadioButton>
#include <QCheckBox>
#include <QApplication>
#include <QMainWindow>
#include "cxVisServices.h"
#include "cxViewService.h"
#include "cxViewGroupData.h"
#include "cxLogger.h"
#include "cxMesh.h"
#include "cxPatientModelService.h"
#include "cxSettings.h"
#include "cxFraxinusSettingKeys.h"

namespace cx {

namespace
{
QCheckBox* createAirwayWallDetailCheckBox()
{
	QCheckBox* retval = new QCheckBox(ViewSelectionWidget::tr("Cartilage rings"));
	retval->setToolTip(ViewSelectionWidget::tr("Show cartilage rings and the membranous wall in the virtual bronchoscopy"));
	retval->setChecked(settings()->value(FraxinusSettingKeys::airwayWallDetail(), true).toBool());
	return retval;
}
} // namespace

ViewSelectionWidget::ViewSelectionWidget(VisServicesPtr services, QWidget* parent):
	BaseWidget(parent, this->getWidgetName(), "View"),
	mServices(services),
	mOpacityValue(1),
	mViewGroupNumber(0)
{

	// Selector for displaying volume or artificial tubes
	mLayoutSelectorGroup = new QButtonGroup(this);
	mSmallVBButton = new QRadioButton(tr("Anyplane"));
	mSmallVBButton->setChecked(true);
	mLargeVBButton = new QRadioButton(tr("ACS"));
	mLayoutSelectorGroup->addButton(mSmallVBButton);
	mLayoutSelectorGroup->addButton(mLargeVBButton);

	// Selector for airway tube opacity
	QButtonGroup *opacitySelectorGroup = new QButtonGroup(this);
	mOpacityOnButton = new QRadioButton(tr("Opacity on"));
	mOpacityOffButton = new QRadioButton(tr("Opacity off"));
	mOpacityOffButton->setChecked(true);
	opacitySelectorGroup->addButton(mOpacityOnButton);
	opacitySelectorGroup->addButton(mOpacityOffButton);

	mAirwayWallDetailCheckBox = createAirwayWallDetailCheckBox();

	QGridLayout* gridLayout = new QGridLayout;
	gridLayout->addWidget(mSmallVBButton,0,0);
	gridLayout->addWidget(mLargeVBButton,1,0);
	gridLayout->addWidget(mOpacityOnButton,0,1);
	gridLayout->addWidget(mOpacityOffButton,1,1);
	gridLayout->addWidget(mAirwayWallDetailCheckBox,2,0,1,2);

	this->setLayout(gridLayout);

	connect(mSmallVBButton, &QRadioButton::clicked, this, &ViewSelectionWidget::displaySmallVB);
	connect(mLargeVBButton, &QRadioButton::clicked, this, &ViewSelectionWidget::displayLargeVB);
	connect(mOpacityOnButton, &QRadioButton::clicked, this, &ViewSelectionWidget::airwayOpacityOn);
	connect(mOpacityOffButton, &QRadioButton::clicked, this, &ViewSelectionWidget::airwayOpacityOff);
	// The setting is shared by the VB and navigation widgets, which each have a check box
	connect(mAirwayWallDetailCheckBox, &QCheckBox::toggled, this, [](bool on) { settings()->setValue(FraxinusSettingKeys::airwayWallDetail(), on); });
	connect(settings(), &Settings::valueChangedFor, this, &ViewSelectionWidget::settingChanged);
}

ViewSelectionWidget::~ViewSelectionWidget()
{
}

QString ViewSelectionWidget::getWidgetName()
{
	return "fraxinus_view_selection_widget";
}

void ViewSelectionWidget::displaySmallVB()
{
	mServices->view()->setActiveLayout("LAYOUT_VB_3D_ANY");
}

void ViewSelectionWidget::displayLargeVB()
{
	mServices->view()->setActiveLayout("LAYOUT_VB_3D_ACS");
}

void ViewSelectionWidget::airwayOpacityOn()
{
	this->setAirwayOpacity(true);
}

void ViewSelectionWidget::airwayOpacityOff()
{
	this->setAirwayOpacity(false);
}

void ViewSelectionWidget::updateDataOnEntry()
{
	this->setAirwayOpacity(mOpacityOnButton->isChecked());
	this->displaySmallVB();
	mSmallVBButton->setChecked(true);
}


void ViewSelectionWidget::settingChanged(QString key)
{
	if(key == FraxinusSettingKeys::airwayWallDetail())
	{
		QSignalBlocker blocker(mAirwayWallDetailCheckBox);
		mAirwayWallDetailCheckBox->setChecked(settings()->value(FraxinusSettingKeys::airwayWallDetail(), true).toBool());
	}
}

void ViewSelectionWidget::displayDataObjects(std::vector<DataPtr> objects)
{
	foreach(DataPtr object, objects)
	{
		if(!object)
			continue;
		mServices->view()->getGroup(mViewGroupNumber)->addData(object->getUid());
	}
}

void ViewSelectionWidget::hideDataObjects(std::vector<DataPtr> objects)
{
	foreach(DataPtr object, objects)
	{
		if(!object)
			continue;
		mServices->view()->getGroup(mViewGroupNumber)->removeData(object->getUid());
	}
}

/// The opacity buttons apply to the object. Adding it again, or another object with the same uid, has no further effect.
void ViewSelectionWidget::addObjectToTubeView(DataPtr object)
{
	if(object && !mTubeViewUids.contains(object->getUid()))
	{
		mTubeViewUids.push_back(object->getUid());
	}
	if(object)
	{
		this->setOpacity(object->getUid()); // a mesh made after the opacity was set
	}
}

void ViewSelectionWidget::setOpacity(QString uid)
{
	MeshPtr mesh = mServices->patient()->getData<Mesh>(uid);
	if(mesh && mesh->getColor().alphaF() != mOpacityValue)
	{
		QColor color = mesh->getColor();
		color.setAlphaF(mOpacityValue);
		mesh->setColor(color);
	}
}

double ViewSelectionWidget::getOpacity()
{
	return mOpacityValue;
}

void ViewSelectionWidget::setAirwayOpacity(bool opacity)
{
	double opacityValueOff = 1.0;
	double opacityValueOn = 0.6;
	if(opacity)
		mOpacityValue = opacityValueOn;
	else
		mOpacityValue = opacityValueOff;

	for(QString uid : mTubeViewUids)
	{
		this->setOpacity(uid);
	}
}

void ViewSelectionWidget::setViewGroupNumber(unsigned int viewGroupNumber)
{
	mViewGroupNumber = viewGroupNumber;
}

} //namespace cx
