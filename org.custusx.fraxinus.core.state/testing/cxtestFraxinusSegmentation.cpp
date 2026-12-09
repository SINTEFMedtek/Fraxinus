/*=========================================================================
This file is part of CustusX, an Image Guided Therapy Application.

Copyright (c) SINTEF Department of Medical Technology.
All rights reserved.

CustusX is released under a BSD 3-Clause license.

See Lisence.txt (https://github.com/SINTEFMedtek/CustusX/blob/master/License.txt) for details.
=========================================================================*/

#include "catch.hpp"
#include <vector>
#include <QFileInfo>
#include "cxFraxinusSegmentations.h"
#include "cxRegServices.h"
#include "cxRaidionics.h"
#include "cxEnumConverter.h"
#include "cxDataLocations.h"

namespace
{
class TestFraxinusSegmentations : public cx::FraxinusSegmentations
{
public:
	TestFraxinusSegmentations() :
		cx::FraxinusSegmentations(cx::RegServices::getNullObjects())
	{}

	QStringList testGetRaidionicsOutputClasses()
	{
		return getRaidionicsOutputClasses(false);
	}
	std::vector<bool*> processedFlags()
	{
		return {&mAirwaysProcessed, &mLungVesselsProcessed, &mLungLobesProcessed, &mNodulesProcessed,
				&mTumorsProcessed, &mLymphNodesProcessed, &mHeartProcessed, &mMediumOrgansProcessed,
				&mSmallOrgansProcessed};
	}
	void testResetProcessedFlags()
	{
		resetProcessedFlags();
	}
	int setSingleTargetSegmentations()
	{
		mSegmentAirways = true;
		mSegmentLymphNodes = true;
		mSegmentTumors = true;
		return 4;
	}
	int setMultipleTargetsSegmentations()
	{
		mSegmentHeart = true;
		mSegmentMediumOrgans = true;
		mSegmentSmallOrgans = true;
		return 3;
	}
	int getNumExpandedTargets()
	{
		QStringList targets = cx::Raidionics::createTargetList(enum2string(cx::lmPULMSYST_HEART));
		int retval = targets.size();
		targets = cx::Raidionics::createTargetList(enum2string(cx::lmMEDIUM_ORGANS_MEDIASTINUM));
		retval += targets.size();
		targets = cx::Raidionics::createTargetList(enum2string(cx::lmSMALL_ORGANS_MEDIASTINUM));
		retval += targets.size();
		return retval;
	}

};
}//namespace

TEST_CASE("FraxinusSegmentations: getFilterScriptsPath", "[unit]")
{
	cx::FraxinusSegmentations segmentations(cx::RegServices::getNullObjects());
	QString scriptFilePath = cx::DataLocations::getFilterScriptsPath();
	CHECK(QFileInfo::exists(scriptFilePath));
	
	QString iniFilePath = scriptFilePath + "python_LungVessels.ini";
	CHECK(QFileInfo::exists(iniFilePath));
}

TEST_CASE("FraxinusSegmentations: resetProcessedFlags() resets every processed flag", "[unit]")
{
	TestFraxinusSegmentations segmentations;
	for (bool* flag : segmentations.processedFlags())
	{
		*flag = true;
	}

	segmentations.testResetProcessedFlags();

	for (bool* flag : segmentations.processedFlags())
	{
		CHECK_FALSE(*flag);
	}
}

TEST_CASE("FraxinusSegmentations: getRaidionicsOutputClasses", "[unit]")
{
	TestFraxinusSegmentations segmentations;
	QStringList outputClasses = segmentations.testGetRaidionicsOutputClasses();
	{
		INFO(outputClasses.join(", ").toStdString());
		CHECK(outputClasses.isEmpty());
	}

	int numSegmentations = segmentations.setSingleTargetSegmentations();
	outputClasses = segmentations.testGetRaidionicsOutputClasses();
	{
		INFO(outputClasses.join(", ").toStdString());
		CHECK(outputClasses.size() == numSegmentations);
	}

	numSegmentations += segmentations.setMultipleTargetsSegmentations();
	outputClasses = segmentations.testGetRaidionicsOutputClasses();
	{
		INFO(outputClasses.join(", ").toStdString());
		CHECK(outputClasses.size() == numSegmentations);
	}

	numSegmentations -= segmentations.setMultipleTargetsSegmentations();//These will be replaced in Raidionics::expandOutputClasses() below
	numSegmentations += segmentations.getNumExpandedTargets();
	outputClasses = cx::Raidionics::expandOutputClasses(outputClasses);
	{
		INFO(outputClasses.join(", ").toStdString());
		CHECK(outputClasses.size() == numSegmentations);
	}

	//Verify that all lung targets are used, and covered by this test
	//The test must be updated when adding new targets (LUNG_MODEL_TARGETS)
	CHECK(outputClasses.size() == cx::otRAIDIONICS_END);
}

TEST_CASE("FraxinusSegmentations: convertToReadableString", "[unit]")
{
	QString string = cx::convertToReadableString("");
	{
		INFO(string.toStdString());
		CHECK((string == ""));
	}

	string = cx::convertToReadableString("test");
	{
		INFO(string.toStdString());
		CHECK((string == ""));
	}
	string = cx::convertToReadableString("Test");
	{
		INFO(string.toStdString());
		CHECK((string == "Test"));
	}
	string = cx::convertToReadableString("TestString");
	{
		INFO(string.toStdString());
		CHECK((string == "Test String"));
	}
	string = cx::convertToReadableString("TestTestString");
	{
		INFO(string.toStdString());
		CHECK((string == "Test Test String"));
	}
	string = cx::convertToReadableString(cx::otLYMPH_NODES);
	{
		INFO(string.toStdString());
		CHECK((string == "Lymph Nodes"));
	}

	for(int target = cx::otAIRWAYS; target < cx::organtypeCOUNT; ++target)
	{
		cx::ORGAN_TYPE targetEnum = cx::ORGAN_TYPE(target);
		string = cx::convertToReadableString(targetEnum);
		if(!string.contains(" "))
			CHECK(string == enum2string(targetEnum));
		else if(targetEnum == cx::otLYMPH_NODES)
			CHECK(string == "Lymph Nodes");
		else if(targetEnum == cx::otVENA_CAVA)
			CHECK(string == "Vena Cava");
	}

}

TEST_CASE("FraxinusSegmentations: the PET CT is placed under the top volume of the thorax CT", "[unit][fraxinus]")
{
	std::map<QString, QString> parents = {{"ct", ""}, {"crop", "ct"}, {"petct", ""}, {"pet", "petct"}};
	std::map<QString, QString> changes = cx::FraxinusSegmentations::findPetRegistrationParents(parents, "petct", "pet", "crop");
	std::map<QString, QString> expected = {{"petct", "ct"}};
	CHECK(changes == expected);
}

TEST_CASE("FraxinusSegmentations: a thorax CT under the PET CT is taken out of it before the registration", "[unit][fraxinus]")
{
	std::map<QString, QString> parents = {{"ct", "petct"}, {"petct", ""}, {"pet", "petct"}};
	std::map<QString, QString> changes = cx::FraxinusSegmentations::findPetRegistrationParents(parents, "petct", "pet", "ct");
	std::map<QString, QString> expected = {{"ct", ""}, {"petct", "ct"}};
	CHECK(changes == expected);

	parents = {{"ct", "pet"}, {"petct", ""}, {"pet", "petct"}};
	changes = cx::FraxinusSegmentations::findPetRegistrationParents(parents, "petct", "pet", "ct");
	CHECK(changes == expected);
}

TEST_CASE("FraxinusSegmentations: the PET CT is placed under a registration frame above the thorax CT", "[unit][fraxinus]")
{
	std::map<QString, QString> parents = {{"ct", "frame_1"}, {"petct", ""}, {"pet", "petct"}};
	std::map<QString, QString> changes = cx::FraxinusSegmentations::findPetRegistrationParents(parents, "petct", "pet", "ct");
	std::map<QString, QString> expected = {{"petct", "ct"}};
	CHECK(changes == expected);
}

TEST_CASE("FraxinusSegmentations: the PET CT is placed also without a PET, and nothing changes without a PET CT", "[unit][fraxinus]")
{
	std::map<QString, QString> parents = {{"ct", ""}, {"petct", ""}};
	std::map<QString, QString> expected = {{"petct", "ct"}};
	CHECK(cx::FraxinusSegmentations::findPetRegistrationParents(parents, "petct", "", "ct") == expected);
	CHECK(cx::FraxinusSegmentations::findPetRegistrationParents(parents, "", "", "ct").empty());
	CHECK(cx::FraxinusSegmentations::findPetRegistrationParents(parents, "petct", "", "").empty());
}

TEST_CASE("FraxinusSegmentations: a thorax CT under a crop of the PET CT is taken out of it", "[unit][fraxinus]")
{
	std::map<QString, QString> parents = {{"ct", "petcrop"}, {"petcrop", "petct"}, {"petct", ""}, {"pet", "petct"}};
	std::map<QString, QString> changes = cx::FraxinusSegmentations::findPetRegistrationParents(parents, "petct", "pet", "ct");
	std::map<QString, QString> expected = {{"ct", ""}, {"petct", "ct"}};
	CHECK(changes == expected);
}

TEST_CASE("FraxinusSegmentations: the PET CT placing ends in a cyclic parent graph", "[unit][fraxinus]")
{
	std::map<QString, QString> parents = {{"a", "b"}, {"b", "a"}, {"petct", ""}, {"pet", "petct"}};
	std::map<QString, QString> changes = cx::FraxinusSegmentations::findPetRegistrationParents(parents, "petct", "pet", "a");
	REQUIRE(changes.count("petct"));
	CHECK(((changes["petct"] == "a") || (changes["petct"] == "b")));
}

TEST_CASE("FraxinusSegmentations: a PET registration with overlapping lungs is accepted", "[unit][fraxinus]")
{
	typedef cx::FraxinusSegmentations S;
	CHECK(S::evaluatePETRegistration(true, 0.8, true, false) == S::pcOK);
	CHECK(S::evaluatePETRegistration(true, 0.8, false, true) == S::pcOK);
}

TEST_CASE("FraxinusSegmentations: a PET registration with too little lung overlap is run again only after a start with the lungs", "[unit][fraxinus]")
{
	typedef cx::FraxinusSegmentations S;
	CHECK(S::evaluatePETRegistration(true, 0.2, true, false) == S::pcRETRY);
	CHECK(S::evaluatePETRegistration(true, 0.2, false, false) == S::pcNOT_VERIFIED);
	CHECK(S::evaluatePETRegistration(true, 0.2, false, true) == S::pcNOT_VERIFIED);
}

TEST_CASE("FraxinusSegmentations: a PET registration whose lung overlap is not measured is run again after a start with the lungs, else not verified", "[unit][fraxinus]")
{
	typedef cx::FraxinusSegmentations S;
	CHECK(S::evaluatePETRegistration(false, 0, true, false) == S::pcRETRY);
	CHECK(S::evaluatePETRegistration(false, 0, false, false) == S::pcNOT_VERIFIED);
	CHECK(S::evaluatePETRegistration(false, 0, true, true) == S::pcNOT_VERIFIED);
}

TEST_CASE("FraxinusSegmentations: the second PET registration is kept only if its lungs overlap more", "[unit][fraxinus]")
{
	typedef cx::FraxinusSegmentations S;
	CHECK(S::keepSecondPETRegistration(true, 0.3, true, 0.8));
	CHECK_FALSE(S::keepSecondPETRegistration(true, 0.4, true, 0.2));
	CHECK_FALSE(S::keepSecondPETRegistration(true, 0.4, true, 0.4));
}

TEST_CASE("FraxinusSegmentations: a measured PET registration is kept over one that is not measured", "[unit][fraxinus]")
{
	typedef cx::FraxinusSegmentations S;
	CHECK(S::keepSecondPETRegistration(false, 0, true, 0.1));
	CHECK_FALSE(S::keepSecondPETRegistration(true, 0.1, false, 0));
	CHECK_FALSE(S::keepSecondPETRegistration(false, 0, false, 0));
}
