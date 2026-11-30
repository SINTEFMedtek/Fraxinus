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
#include <QDoubleSpinBox>
#include <QLabel>
#include "cxSettings.h"
#include "cxAirwayMucosaShader.h"

namespace cx {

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

	mAirwayWallDetailCheckBox = new QCheckBox(tr("Cartilage rings"));
	mAirwayWallDetailCheckBox->setToolTip(tr("Show cartilage rings and the membranous wall in the virtual bronchoscopy"));
	mAirwayWallDetailCheckBox->setChecked(settings()->value(airwayWallDetailSettingKey(), true).toBool());

	QGridLayout* gridLayout = new QGridLayout;
	gridLayout->addWidget(mSmallVBButton,0,0);
	gridLayout->addWidget(mLargeVBButton,1,0);
	gridLayout->addWidget(mOpacityOnButton,0,1);
	gridLayout->addWidget(mOpacityOffButton,1,1);
	gridLayout->addWidget(mAirwayWallDetailCheckBox,2,0,1,2);
	this->addVesselTuning(gridLayout, 3); // TEMPORARY

	this->setLayout(gridLayout);

	connect(mSmallVBButton, &QRadioButton::clicked, this, &ViewSelectionWidget::displaySmallVB);
	connect(mLargeVBButton, &QRadioButton::clicked, this, &ViewSelectionWidget::displayLargeVB);
	connect(mOpacityOnButton, &QRadioButton::clicked, this, &ViewSelectionWidget::airwayOpacityOn);
	connect(mOpacityOffButton, &QRadioButton::clicked, this, &ViewSelectionWidget::airwayOpacityOff);
	// The setting is shared by the VB and navigation widgets, which each have a check box
	connect(mAirwayWallDetailCheckBox, &QCheckBox::toggled, this, [](bool on) { settings()->setValue(airwayWallDetailSettingKey(), on); });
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


/** TEMPORARY: for finding the best vessel and mucosa settings, to be removed. Changes apply at once and are stored in the settings. */
void ViewSelectionWidget::addVesselTuning(QGridLayout* layout, int row)
{
	AirwayMucosaShaderParameters current = AirwayMucosaShaderParameters::fromSettings();

	QDoubleSpinBox* strength = new QDoubleSpinBox;
	strength->setRange(0.0, 2.0);
	strength->setSingleStep(0.1);
	strength->setDecimals(2);
	strength->setValue(current.vesselStrength);
	strength->setToolTip(tr("Vessel strength: 0 no vessels, 1 as measured from video, 2 stronger"));

	QDoubleSpinBox* tileSize = new QDoubleSpinBox;
	tileSize->setRange(1.0, 40.0);
	tileSize->setSingleStep(0.5);
	tileSize->setDecimals(1);
	tileSize->setSuffix(" mm");
	tileSize->setValue(current.videoTexture.isEmpty() ? current.tileSize : current.videoTextureTileSize);
	tileSize->setToolTip(tr("Vessel size: the vessel pattern repeats after this distance. Larger gives larger and fewer vessels"));

	layout->addWidget(new QLabel(tr("Vessel strength")), row, 0);
	layout->addWidget(strength, row, 1);
	layout->addWidget(new QLabel(tr("Vessel size")), row + 1, 0);
	layout->addWidget(tileSize, row + 1, 1);

	QDoubleSpinBox* relief = new QDoubleSpinBox;
	relief->setRange(0.0, 3.0);
	relief->setSingleStep(0.05);
	relief->setDecimals(2);
	relief->setValue(current.bumpStrength);
	relief->setToolTip(tr("Fine relief of the mucosa: 0 smooth"));

	QDoubleSpinBox* wetness = new QDoubleSpinBox;
	wetness->setRange(0.0, 2.0);
	wetness->setSingleStep(0.1);
	wetness->setDecimals(2);
	wetness->setValue(current.wetness);
	wetness->setToolTip(tr("Wetness: sharper and stronger highlights. 0 dry"));

	layout->addWidget(new QLabel(tr("Mucosa relief")), row + 2, 0);
	layout->addWidget(relief, row + 2, 1);
	layout->addWidget(new QLabel(tr("Wetness")), row + 3, 0);
	layout->addWidget(wetness, row + 3, 1);

	connect(relief, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [](double value)
	{
		settings()->setValue(AirwayMucosaShaderParameters::bumpStrengthSettingKey(), value);
	});
	connect(wetness, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [](double value)
	{
		settings()->setValue(AirwayMucosaShaderParameters::wetnessSettingKey(), value);
	});
	connect(strength, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [](double value)
	{
		settings()->setValue(AirwayMucosaShaderParameters::vesselStrengthSettingKey(), value);
	});
	connect(tileSize, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [](double value)
	{
		settings()->setValue(AirwayMucosaShaderParameters::vesselTileSizeSettingKey(), value);
	});

	// Scope light, read by CameraStyleForView in CustusX
	QDoubleSpinBox* falloff = new QDoubleSpinBox;
	falloff->setRange(3.0, 200.0);
	falloff->setSingleStep(2.0);
	falloff->setDecimals(0);
	falloff->setSuffix(" mm");
	falloff->setValue(settings()->value("View3D/scopeLightFalloff", 20.0).toDouble());
	falloff->setToolTip(tr("Light falloff: the distance where the scope light has fallen to a third. Shorter makes distant branches darker"));

	QDoubleSpinBox* ambient = new QDoubleSpinBox;
	ambient->setRange(0.0, 0.3);
	ambient->setSingleStep(0.01);
	ambient->setDecimals(2);
	ambient->setValue(settings()->value("View3D/scopeAmbient", 0.02).toDouble());
	ambient->setToolTip(tr("Ambient light: the least light on all walls, also the distant ones. 0 lets them go black"));

	layout->addWidget(new QLabel(tr("Light falloff")), row + 4, 0);
	layout->addWidget(falloff, row + 4, 1);
	layout->addWidget(new QLabel(tr("Ambient light")), row + 5, 0);
	layout->addWidget(ambient, row + 5, 1);

	connect(falloff, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [](double value)
	{
		settings()->setValue("View3D/scopeLightFalloff", value);
	});
	connect(ambient, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [](double value)
	{
		settings()->setValue("View3D/scopeAmbient", value);
	});

	QDoubleSpinBox* carina = new QDoubleSpinBox;
	carina->setRange(0.0, 2.0);
	carina->setSingleStep(0.1);
	carina->setDecimals(2);
	carina->setValue(current.carinaHighlight);
	carina->setToolTip(tr("Carina brightness: the stretched mucosa on the carina ridges is paler, with fewer vessels. 0 off, 2 wider and stronger"));
	layout->addWidget(new QLabel(tr("Carina brightness")), row + 6, 0);
	layout->addWidget(carina, row + 6, 1);
	connect(carina, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [](double value)
	{
		settings()->setValue(AirwayMucosaShaderParameters::carinaHighlightSettingKey(), value);
	});
}

/// Show cartilage rings and the membranous wall in the fly-through view
QString ViewSelectionWidget::airwayWallDetailSettingKey()
{
	return "Fraxinus/airwayWallDetail";
}

void ViewSelectionWidget::settingChanged(QString key)
{
	if(key == airwayWallDetailSettingKey())
	{
		QSignalBlocker blocker(mAirwayWallDetailCheckBox);
		mAirwayWallDetailCheckBox->setChecked(settings()->value(airwayWallDetailSettingKey(), true).toBool());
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
