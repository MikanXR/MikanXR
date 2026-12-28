// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ComponentFwd.h"
#include "ObjectFwd.h"
#include "ColliderComponent.h"

// The clickable area of an object's viewport icon. The icon keeps a constant pixel size, so the
// collider sizes itself from the primary viewport's camera on each query.
class IconColliderComponent : public ColliderComponent
{
public:
	IconColliderComponent(MikanObjectWeakPtr owner);

	inline static const std::string k_componentClassName= "IconColliderComponent";
	virtual std::string getComponentClassName() const override { return k_componentClassName; }

	virtual bool computeRayIntersection(const ColliderRaycastHitRequest& request,
										ColliderRaycastHitResult& outResult) const override;

	// Adds the collider to an object whose root carries an icon
	static void addToObject(MikanObjectPtr ownerObject);
};
