#pragma once

#include "AssetReference.h"
#include "LocText.h"

// A take recorder shot a file video source replays, named by the shot.json in its shot folder
class ShotAssetReference : public AssetReference
{
public:
	ShotAssetReference()= default;

	inline static const std::string k_assetClassName= "ShotAssetReference";
	virtual std::string getClassName() const override { return k_assetClassName; }
	virtual std::string getAssetTypeName() const override { return "Shot"; }
	virtual const char* editorGetIcon() const override { return ICON_FK_VIDEO_CAMERA; }

protected:
	// The plate's first frame
	virtual void rebuildPreview() override;
};

class ShotAssetReferenceFactory : public TypedAssetReferenceFactory<ShotAssetReference, AssetReferenceConfig>
{
public:
	ShotAssetReferenceFactory();

	virtual std::string getAssetTypeName() const { return "Shot"; }
	virtual char const* getFileDialogTitle() const { return locText("assets.loadShotDialogTitle"); }
	virtual char const* const* getFilterPatterns() const { return getShotFilterPatterns(); }
	virtual int getFilterPatternCount() const { return getShotFilterPatternCount(); }
	virtual char const* getFilterDescription() const { return locText("assets.shotFilterDescription"); }

	static std::string getDefaultRecordingsPath();
	static char const* const* getShotFilterPatterns()
	{
		static const char* filterItems[1]= {"shot.json"};
		return filterItems;
	}
	static int getShotFilterPatternCount() { return 1; }
};
