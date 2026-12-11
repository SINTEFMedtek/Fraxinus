/*=========================================================================
This file is part of CustusX, an Image Guided Therapy Application.

Copyright (c) SINTEF Department of Medical Technology.
All rights reserved.

CustusX is released under a BSD 3-Clause license.

See Lisence.txt (https://github.com/SINTEFMedtek/CustusX/blob/master/License.txt) for details.
=========================================================================*/
#include "catch.hpp"
#include "cxFraxinusAirwayWalls.h"
#include <vtkSphereSource.h>
#include <vtkPolyData.h>
#include <vtkPoints.h>

namespace cxtest
{

TEST_CASE("FraxinusAirwayWalls: the fingerprint of the airway walls is compared with a tolerance", "[unit][fraxinus]")
{
	QString fingerprint = "1000 2000 -10.000 10.000 -20.000 20.000 0.000 30.000 12345";
	CHECK(cx::FraxinusAirwayWalls::isSameSource(fingerprint, fingerprint));
	// Saving and loading changes the coordinates slightly
	CHECK(cx::FraxinusAirwayWalls::isSameSource(fingerprint, "1000 2000 -10.004 10.000 -20.000 19.999 0.000 30.040 12345"));
	CHECK_FALSE(cx::FraxinusAirwayWalls::isSameSource(fingerprint, "1000 2000 -10.100 10.000 -20.000 20.000 0.000 30.000 12345"));
	CHECK_FALSE(cx::FraxinusAirwayWalls::isSameSource(fingerprint, "1001 2000 -10.000 10.000 -20.000 20.000 0.000 30.000 12345"));
	CHECK_FALSE(cx::FraxinusAirwayWalls::isSameSource(fingerprint, "1000 2000 -10.000 10.000 -20.000 20.000 0.000 30.000 12346")); // other colors
	CHECK_FALSE(cx::FraxinusAirwayWalls::isSameSource(fingerprint, "1000 2000 -10.0 10.0 -20.0 20.0 0.0 30.0")); // an earlier format
	CHECK_FALSE(cx::FraxinusAirwayWalls::isSameSource(fingerprint, "1000 2000 x 10.000 -20.000 20.000 0.000 30.000 12345"));
	CHECK_FALSE(cx::FraxinusAirwayWalls::isSameSource("", ""));
}

TEST_CASE("FraxinusAirwayWalls: the fingerprint is the same for the same airway walls and differs when moved", "[unit][fraxinus]")
{
	vtkSmartPointer<vtkSphereSource> sphere = vtkSmartPointer<vtkSphereSource>::New();
	sphere->SetRadius(10);
	sphere->Update();
	vtkPolyDataPtr walls = vtkPolyDataPtr::New();
	walls->DeepCopy(sphere->GetOutput());
	QString fingerprint = cx::FraxinusAirwayWalls::sourceFingerprint(walls);
	CHECK(cx::FraxinusAirwayWalls::isSameSource(fingerprint, cx::FraxinusAirwayWalls::sourceFingerprint(walls)));

	for(vtkIdType i = 0; i < walls->GetNumberOfPoints(); ++i)
	{
		double p[3];
		walls->GetPoint(i, p);
		p[0] += 1.0;
		walls->GetPoints()->SetPoint(i, p);
	}
	walls->GetPoints()->Modified();
	CHECK_FALSE(cx::FraxinusAirwayWalls::isSameSource(fingerprint, cx::FraxinusAirwayWalls::sourceFingerprint(walls)));
}

} // namespace cxtest
