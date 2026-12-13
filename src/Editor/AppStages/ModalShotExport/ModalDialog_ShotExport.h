#pragma once

//-- includes -----
#include "Shared/ModalDialog.h"

#include <memory>

class AppStage;
class ShotExporter;
struct ShotExportRequest;

//-- definitions -----

// Runs a shot export and shows it: a progress bar with Cancel while it runs,
// then the folder it wrote, or why it did not, with Close
class ModalDialog_ShotExport : public ModalDialog
{
public:
	ModalDialog_ShotExport(AppStage* ownerAppStage);
	virtual ~ModalDialog_ShotExport();

	// Pushes the dialog and starts the export
	static bool startShotExport(AppStage* appStage, const ShotExportRequest& request);

	virtual void onGui() override;

private:
	void drawProgress();
	void drawResult();
	void onClose();

	std::unique_ptr<ShotExporter> m_exporter;
	bool m_bCancelRequested= false;
};
