#include "v8datamodel/CharacterAppearance.h"
#include "v8datamodel/PartInstance.h"
#include "v8datamodel/Decal.h"

namespace RBX
{
	void CharacterAppearance::onAncestorChanged(const AncestorChanged& event)
	{
		if (event.child == this && Network::Players::backendProcessing(this, false))
		{
			Humanoid* humanoid = Humanoid::modelIsCharacter(getParent());
			if (humanoid)
				apply(humanoid);
		}
	}

	bool CharacterAppearance::askSetParent(const Instance* instance) const
	{
		return dynamic_cast<const ModelInstance*>(instance) != NULL;
	}

	const char* const sShirtGraphic = "ShirtGraphic";

	ShirtGraphic::ShirtGraphic()
	{
		setName("Shirt Graphic");
	}
	
	void ShirtGraphic::apply(Humanoid* humanoid)
	{
		PartInstance* torso = humanoid->getTorso();
		if (torso)
		{
			Decal* decal = torso->findFirstChildOfType<Decal>();
			if (decal)
				decal->setTexture(graphic);
		}
	}

	const char* const sShirt = "Shirt";

	Reflection::BoundProp<BrickColor, 1> Shirt::prop_leftSleeveColor("LeftSleeveColor", "Appearance", &Shirt::leftSleeveColor, &Shirt::dataChanged, Reflection::PropertyDescriptor::STANDARD);
	Reflection::BoundProp<BrickColor, 1> Shirt::prop_rightSleeveColor("RightSleeveColor", "Appearance", &Shirt::rightSleeveColor, &Shirt::dataChanged, Reflection::PropertyDescriptor::STANDARD);
	Reflection::BoundProp<BrickColor, 1> Shirt::prop_torsoColor("TorsoColor", "Appearance", &Shirt::torsoColor, &Shirt::dataChanged, Reflection::PropertyDescriptor::STANDARD);

	Shirt::Shirt()
		: leftSleeveColor(BrickColor::lego_23),
		  rightSleeveColor(BrickColor::lego_23),
		  torsoColor(BrickColor::lego_1)
	{
		setName("Shirt");
	}

	void Shirt::apply(Humanoid* humanoid)
	{
		ShirtGraphic::apply(humanoid);

		PartInstance* torso = humanoid->getTorso();
		if (torso)
			torso->setColor(torsoColor);

		PartInstance* leftArm = humanoid->getLeftArm();
		if (leftArm)
			leftArm->setColor(leftSleeveColor);

		PartInstance* rightArm = humanoid->getRightArm();
		if (rightArm)
			rightArm->setColor(rightSleeveColor);
	}

	const char* const sSkin = "Skin";

	Reflection::BoundProp<BrickColor, 1> Skin::prop_skinColor("SkinColor", "Appearance", &Skin::skinColor, &Skin::dataChanged, Reflection::PropertyDescriptor::STANDARD);

	Skin::Skin()
		: skinColor(BrickColor::lego_226)
	{
		setName("Skin");
	}

	void Skin::apply(Humanoid* humanoid)
	{
		bool hasShirt = getParent()->findFirstChildOfType<Shirt>() != NULL;

		PartInstance* head = humanoid->getHead();
		if (head)
			head->setColor(skinColor);

		PartInstance* leftLeg = humanoid->getLeftLeg();
		if (leftLeg)
			leftLeg->setColor(skinColor);

		PartInstance* rightLeg = humanoid->getRightLeg();
		if (rightLeg)
			rightLeg->setColor(skinColor);

		if (!hasShirt)
		{
			PartInstance* torso = humanoid->getTorso();
			if (torso)
				torso->setColor(skinColor);

			PartInstance* leftArm = humanoid->getLeftArm();
			if (leftArm)
				leftArm->setColor(skinColor);

			PartInstance* rightArm = humanoid->getRightArm();
			if (rightArm)
				rightArm->setColor(skinColor);
		}
	}

	const char* const sBodyColors = "BodyColors";

	Reflection::BoundProp<BrickColor, 1> BodyColors::prop_HeadColor("HeadColor", "Appearance", &BodyColors::headColor, &BodyColors::dataChanged, Reflection::PropertyDescriptor::STANDARD);
	Reflection::BoundProp<BrickColor, 1> BodyColors::prop_LeftArmColor("LeftArmColor", "Appearance", &BodyColors::leftArmColor, &BodyColors::dataChanged, Reflection::PropertyDescriptor::STANDARD);
	Reflection::BoundProp<BrickColor, 1> BodyColors::prop_RightArmColor("RightArmColor", "Appearance", &BodyColors::rightArmColor, &BodyColors::dataChanged, Reflection::PropertyDescriptor::STANDARD);
	Reflection::BoundProp<BrickColor, 1> BodyColors::prop_TorsoColor("TorsoColor", "Appearance", &BodyColors::torsoColor, &BodyColors::dataChanged, Reflection::PropertyDescriptor::STANDARD);
	Reflection::BoundProp<BrickColor, 1> BodyColors::prop_LeftLegColor("LeftLegColor", "Appearance", &BodyColors::leftLegColor, &BodyColors::dataChanged, Reflection::PropertyDescriptor::STANDARD);
	Reflection::BoundProp<BrickColor, 1> BodyColors::prop_RightLegColor("RightLegColor", "Appearance", &BodyColors::rightLegColor, &BodyColors::dataChanged, Reflection::PropertyDescriptor::STANDARD);

	BodyColors::BodyColors()
		: headColor(BrickColor::lego_226),
		  leftArmColor(BrickColor::lego_226),
		  rightArmColor(BrickColor::lego_226),
		  torsoColor(BrickColor::lego_28),
		  leftLegColor(BrickColor::lego_23),
		  rightLegColor(BrickColor::lego_23)
	{
		setName("Body Colors");
	}

	void BodyColors::apply(Humanoid* humanoid)
	{
		Skin* skin = getParent()->findFirstChildOfType<Skin>();

		if (!skin)
		{
			bool hasShirt = getParent()->findFirstChildOfType<Shirt>() != NULL;

			PartInstance* head = humanoid->getHead();
			if (head)
				head->setColor(headColor);

			PartInstance* leftLeg = humanoid->getLeftLeg();
			if (leftLeg)
				leftLeg->setColor(leftLegColor);

			PartInstance* rightLeg = humanoid->getRightLeg();
			if (rightLeg)
				rightLeg->setColor(rightLegColor);

			if (!hasShirt)
			{
				PartInstance* torso = humanoid->getTorso();
				if (torso)
					torso->setColor(torsoColor);

				PartInstance* leftArm = humanoid->getLeftArm();
				if (leftArm)
					leftArm->setColor(leftArmColor);

				PartInstance* rightArm = humanoid->getRightArm();
				if (rightArm)
					rightArm->setColor(rightArmColor);
			}
		}
	}
}
