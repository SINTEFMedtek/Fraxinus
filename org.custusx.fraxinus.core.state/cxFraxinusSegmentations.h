/*=========================================================================
This file is part of CustusX, an Image Guided Therapy Application.

Copyright (c) SINTEF Department of Medical Technology.
All rights reserved.

CustusX is released under a BSD 3-Clause license.

See Lisence.txt (https://github.com/SINTEFMedtek/CustusX/blob/master/License.txt) for details.
=========================================================================*/

#ifndef CXFRAXINUSSEGMENTATIONS_H
#define CXFRAXINUSSEGMENTATIONS_H

#include "org_custusx_fraxinus_core_state_Export.h"
#include <memory>
#include <map>
#include <functional>

#include <QDialog>
#include <QCheckBox>
#include <QMap>
#include <QDateTime>
#include "cxFilterTimedAlgorithm.h"
#include "cxTimedAlgorithmProgressBar.h"
#include "cxDefinitions.h"
#include "cxElastixManager.h"

class QGridLayout;
class QProgressBar;

namespace cx
{
typedef std::shared_ptr<class FraxinusSegmentations> FraxinusSegmentationsPtr;
typedef std::shared_ptr<class BinaryThinningImageFilter3DFilter> BinaryThinningImageFilter3DFilterPtr;
typedef std::shared_ptr<class GenericScriptFilter> GenericScriptFilterPtr;
class DisplayTimerWidget;

class org_custusx_fraxinus_core_state_EXPORT FraxinusSegmentations : public QObject
{
	Q_OBJECT
public:
	enum PET_CHECK
	{
		pcOK, ///< The lungs of the registered PET CT and the thorax CT overlap
		pcRETRY, ///< Too little overlap after a start with the lungs matched: run again from the volume centers
		pcNOT_VERIFIED ///< Too little overlap, or it could not be measured
	};

	FraxinusSegmentations(RegServicesPtr services);
	~FraxinusSegmentations();
	
	ImagePtr findAndLabelThoraxCT() const;

	BranchListPtr getBranchList();

	void createSelectSegmentationBox();
	void startSegmentationWithOptions(bool airways, bool lymphNodes, bool heart,
	                                   bool mediumOrgans, bool smallOrgans, bool tumors,
	                                   bool lungVessels, bool lungLobes);
	void setProcessingInfoParentWidget(QWidget* container);
	void createProcessingInfo();
	void performPETCTregistration();
	void performPythonSegmentation(ImagePtr image);
	void performMLSegmentation(ImagePtr image);
	void postProcessTumors();
	void checkIfSegmentationSucceeded();
	void close();
	static std::vector<QString> getLobeNameFromPositions(std::vector<Vector3D> positions_r, CoreServicesPtr services);
	static std::map<QString, QString> findPetRegistrationParents(std::map<QString, QString> parents, QString petCt, QString pet, QString thoraxCt); ///< New parents (uid to parent) that let the PET CT and PET move alone under the top volume of the thorax CT
	static PET_CHECK evaluatePETRegistration(bool measured, double overlap, bool startedFromLungs, bool retried); ///< overlap: share [0-1] of the lungs of the PET CT and the thorax CT that overlap after the registration
	static bool keepSecondPETRegistration(bool firstMeasured, double firstOverlap, bool secondMeasured, double secondOverlap); ///< The second, from the volume centers, only if its overlap is measured and larger

signals:
	void segmentationFinished();
	void postProcessAirwaysFinished();
	void centerlineReady();
	void centerlineGenerationFailed();

protected:
	bool mSegmentAirways = false;
	bool mSegmentLymphNodes = false;
	bool mSegmentHeart = false;
	bool mSegmentMediumOrgans = false;
	bool mSegmentSmallOrgans = false;
	bool mSegmentTumors = false;
	bool mSegmentLungVessels = false;
	bool mSegmentLungLobes = false;
	//bool mSegmentNodules = false;
	bool mRegisterPET = false;
	bool mAirwaysProcessed = false;
	bool mLungVesselsProcessed = false;
	bool mLungLobesProcessed = false;
	bool mNodulesProcessed = false;
	bool mTumorsProcessed = false;
	bool mLymphNodesProcessed = false;
	bool mHeartProcessed = false;
	bool mMediumOrgansProcessed = false;
	bool mSmallOrgansProcessed = false;

	QStringList getRaidionicsOutputClasses(bool startTimers = true);
	void setElastixParameters();
	void placeUnderThoraxCT(ImagePtr petCt, ImagePtr pet, ImagePtr thoraxCt); ///< The PET CT moves alone in the registration, with its PET, and stays connected to the top volume of the thorax CT
	void resetProcessedFlags();

public slots:
	void updateSelectSegmentationBox();

private slots:
	void patientChanged();
	void selectAll(bool checked);
	void imageSelected();
	void cancel();
	void runPythonFilterSlot();
	void runMLFilterSlot();
	void pythonFinishedSlot();
	void MLFinishedSlot1();
	void MLFinishedSlot2();
	void runElastixSlot();
	void elastixFinishedSlot();

	void showProcessingInfoFinished();
	void closeSegmentationInfo();
	void postProcessAirwaysSlot();
	void centerlineFinishedSlot();
	void onScriptOutput(const QString& line);
	void centerlineProgressTick();
	void PETProgressTick();
	void PETWaitTick();

private:
	struct PETRun
	{
		QDateTime start;
		QStringList copies; ///< uids of the deformed PET CT and PET made by the run
		bool measured = false;
		double overlap = 0; ///< Share [0-1] of the lungs of the PET CT and the thorax CT that overlap
	};
	void startPETRegistration(bool fromLungs);
	PETRun& getCurrentPETRun();
	static QString describeOverlap(const PETRun& run);
	void measurePETRegistration(PETRun* run);
	void addLastPETCopy(PETRun* run);
	void waitForPETRegistrationToEnd(std::function<void()> then);
	void startSecondPETRegistration();
	void decideBetweenPETRegistrations();
	void keepFirstPETRegistration();
	void removeCopies(const QStringList& uids);
	void undoPETRegistration(const PETRun& run);
	void finishPETRegistration(bool verified);
	std::map<QString, QString> getParents() const; ///< uid to parent space of all data
	void resetProcessingInfoState();
	QGridLayout* buildProcessingInfoLayout();
	void showProcessingInfoLayout(QGridLayout* layout);
	void deleteTumorsAndNodulesVolumes();
	std::vector<QString> getLobeOfTumors(std::vector<MeshPtr> tumorMeshes);
	vtkImageDataPtr mergeTumorVolumes(ImagePtr tumorsVolume, ImagePtr nodulesVolume);
	void setNumberAndSizeToTumorVolumes(std::vector<MeshPtr> tumorMeshes, std::vector<double> tumorSizes, std::vector<QString> lobeNames);

	RegServicesPtr mServices;
	
	FilterPtr mCurrentFilter;
	GenericScriptFilterPtr mCurrentScriptFilter;
	FilterTimedAlgorithmPtr mThread;
	FilterTimedAlgorithmPtr mCenterlineThread;
	TimedAlgorithmProgressBar* mTimedAlgorithmProgressBar;
	BinaryThinningImageFilter3DFilterPtr mBinaryThinningImageFilter3DFilter;
	
	QDialog* mSegmentationSelectionInput = nullptr;
	QDialog* mSegmentationProcessingInfo = nullptr;
	QDialog* mSegmentationFinishedInfo = nullptr;
	QWidget* mProcessingInfoParentWidget = nullptr;
	QMap<LUNG_STRUCTURES, QProgressBar*> mProgressBars;
	QMap<LUNG_STRUCTURES, DisplayTimerWidget*> mTimerWidgets;
	DisplayTimerWidget* mActiveTimerWidget = nullptr;
	QMap<LUNG_STRUCTURES, QCheckBox*> mCheckBoxes;
	QCheckBox* mCheckBoxSelectAll = nullptr;
	LUNG_STRUCTURES mCurrentSegmentationType;
	BranchListPtr mBranchList;
	ElastixManagerPtr mElastixManager;
	QPushButton* mOKbutton = nullptr;
	QPushButton* mCancelbutton = nullptr;
	QPushButton *mOKbuttonProcessingFinished = nullptr;

	void setMeshNameAndStopTimer(ORGAN_TYPE target);
	void setMeshName(ORGAN_TYPE target);///< Needs to be called after patient()->insertData to work. Better to use: setMeshNameAndType(MeshPtr mesh, ORGAN_TYPE target)
	void setMeshNameAndType(MeshPtr mesh, ORGAN_TYPE target);
	void stopTimer(ORGAN_TYPE target, bool checkVolume = false);
	void generateCenterline();
	bool runRaidionics(GenericScriptFilterPtr scriptFilter);
	DisplayTimerWidget *getTimer(ORGAN_TYPE target);
	QProgressBar* getProgressBar(LUNG_STRUCTURES type);
	QProgressBar* getRaidionicsBarForLine(const QString& line);
	int scaledPipelineValue(int val) const;

	QProgressBar* mCurrentRaidionicsBar = nullptr;
	bool mRaidionicsInInference = false;
	int mPipelineCurrentStep = 1;
	int mPipelineTotalSteps = 1;
	QTimer* mCenterlineProgressTimer = nullptr;
	int mCenterlineProgressTicks = 0;
	QTimer* mPETProgressTimer = nullptr;
	int mPETProgressTicks = 0;
	bool mPETRegistrationRetried = false;
	QString mPETCTUid; ///< The PET CT being registered, as its deformed copies get the same image type
	QString mPETUid;
	PETRun mFirstPETRun; ///< Started with the lungs matched
	PETRun mSecondPETRun; ///< Started with the volume centers matched, if the first overlapped too little
	std::function<void()> mAfterPETWait;
	QTimer* mPETWaitTimer = nullptr;
	int mPETWaitTicks = 0;
	int mPETIdleTicks = 0; ///< Checks in a row without Elastix or Transformix running
};
}//cx
#endif // CXFRAXINUSSEGMENTATIONS_H
