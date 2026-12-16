#include "humanoid/Humanoid.h"
#include "humanoid/Running.h"
#include "humanoid/FallingDown.h"
#include "v8datamodel/Tool.h"
#include "v8datamodel/PartInstance.h"
#include "v8datamodel/JointInstance.h"
#include "v8datamodel/ModelInstance.h"
#include "v8datamodel/Workspace.h"
#include "v8datamodel/Teams.h"
#include "v8world/World.h"
#include "util/Color.h"
#include "Network/Players.h"
#include "AppDraw/DrawAdorn.h"

namespace RBX
{
	char* sHumanoid = "Humanoid";

	Reflection::PropDescriptor<Humanoid, G3D::Vector3> propWalkToPoint("WalkToPoint", "Control", &Humanoid::getWalkToPoint, &Humanoid::setWalkToPoint, Reflection::PropertyDescriptor::STREAMING);
	Reflection::PropDescriptor<Humanoid, G3D::Vector3> propWalkDirection("WalkDirection", "Control", &Humanoid::getWalkDirection, &Humanoid::setWalkDirection, Reflection::PropertyDescriptor::STREAMING);
	Reflection::PropDescriptor<Humanoid, float> propWalkRotationalVelocity("WalkRotationalVelocity", "Control", &Humanoid::getWalkRotationalVelocity, &Humanoid::setWalkRotationalVelocity, Reflection::PropertyDescriptor::STREAMING);
	Reflection::PropDescriptor<Humanoid, bool> propJump("Jump", "Control", &Humanoid::getJump, &Humanoid::setJump, Reflection::PropertyDescriptor::STREAMING);
	Reflection::PropDescriptor<Humanoid, G3D::Vector3> propTargetPoint("TargetPoint", "Control", &Humanoid::getTargetPoint, &Humanoid::setTargetPoint, Reflection::PropertyDescriptor::STREAMING);
	Reflection::PropDescriptor<Humanoid, bool> propSit("Sit", "Control", &Humanoid::getSit, &Humanoid::setSit, Reflection::PropertyDescriptor::STREAMING);

	Reflection::BoundFuncDesc<Humanoid, void(G3D::Vector3, boost::shared_ptr<Instance>), 2> func_MoveTo(&Humanoid::moveTo2, "MoveTo", "location", "part", Reflection::FunctionDescriptor::AnyCaller);

	Reflection::RefPropDescriptor<Humanoid, PartInstance> propTorso("Torso", "Data", &Humanoid::getTorso, &Humanoid::setTorso, Reflection::PropertyDescriptor::STANDARD);
	Reflection::RefPropDescriptor<Humanoid, PartInstance> propLeftLeg("LeftLeg", "Data", &Humanoid::getLeftLeg, &Humanoid::setLeftLeg, Reflection::PropertyDescriptor::STANDARD);
	Reflection::RefPropDescriptor<Humanoid, PartInstance> propRightLeg("RightLeg", "Data", &Humanoid::getRightLeg, &Humanoid::setRightLeg, Reflection::PropertyDescriptor::STANDARD);
	Reflection::RefPropDescriptor<Humanoid, PartInstance> propWalkToPart("WalkToPart", "Control", &Humanoid::getWalkToPart, &Humanoid::setWalkToPart, Reflection::PropertyDescriptor::STREAMING);

	Reflection::BoundProp<float, 1> Humanoid::propHealth("Health", "Game", &Humanoid::health, &Humanoid::onChangedHealth, Reflection::PropertyDescriptor::STANDARD);
	Reflection::BoundProp<float, 1> Humanoid::propMaxHealth("MaxHealth", "Game", &Humanoid::maxHealth, Reflection::PropertyDescriptor::STANDARD);
	Reflection::SignalDesc<Humanoid, void(void)> Humanoid::event_Died("Died");
	Reflection::SignalDesc<Humanoid, void(float)> Humanoid::event_Running("Running", "speed");
	Reflection::SignalDesc<Humanoid, void(float)> Humanoid::event_Climbing("Climbing", "speed");
	Reflection::SignalDesc<Humanoid, void(bool)> Humanoid::event_Jumping("Jumping", "active");
	Reflection::SignalDesc<Humanoid, void(bool)> Humanoid::event_FreeFalling("FreeFalling", "active");
	Reflection::SignalDesc<Humanoid, void(bool)> Humanoid::event_GettingUp("GettingUp", "active");
	Reflection::SignalDesc<Humanoid, void(bool)> Humanoid::event_FallingDown("FallingDown", "active");
	Reflection::SignalDesc<Humanoid, void(bool)> Humanoid::event_Seated("Seated", "active");

	Humanoid::Humanoid()
		: health(100.0f),
		  maxHealth(100.0f),
		  walkMode(DIRECTION_MOVE),
		  walkTimer(0),
		  walkRotationalVelocity(0.0f),
		  jump(false),
		  imDead(false),
		  hadHeadJoint(false),
		  sit(false),
		  world(NULL)
	{
		setName("Humanoid");
	}

	Humanoid::~Humanoid() 
	{
		RBXASSERT(!world);
	}

	PartInstance* Humanoid::getHeadFromCharacter(const ModelInstance* character)
	{
		return character ? dynamic_cast<PartInstance*>(character->findFirstChildByName("Head")) : NULL;
	}

	G3D::CoordinateFrame Humanoid::getTopOfHead() const
	{
		return G3D::CoordinateFrame(G3D::Vector3(0.0f, 0.5f, 0.0f));
	}

	void Humanoid::renderWaypoint(Adorn* adorn, const G3D::Vector3& waypoint)
	{
		DrawAdorn::cylinder(adorn, G3D::CoordinateFrame(waypoint), 1, 0.2f, 1.0f, G3D::Color3::green());
	}

	bool Humanoid::askSetParent(const Instance* instance) const
	{
		return dynamic_cast<const ModelInstance*>(instance) != NULL;
	}

	ContactManager* Humanoid::getContactManager()
	{
		World* world = Workspace::getWorldIfInWorkspace(this);
		return world ? &world->getContactManager() : NULL;
	}

	PartInstance* Humanoid::getLocalHeadFromContext(const Instance* context)
	{
		return getHeadFromCharacter(Network::Players::findLocalCharacter(context));
	}

	ModelInstance* Humanoid::getCharacterFromHumanoid(Humanoid* humanoid)
	{
		if (humanoid)
		{
			if (ModelInstance* character = dynamic_cast<ModelInstance*>(humanoid->getParent()))
				return character;
		}

		return NULL;
	}


	bool Humanoid::hasWalkToPoint(G3D::Vector3& worldPosition) const
	{
		if (walkToPart && Workspace::findWorkspace(this) && Workspace::contextInWorkspace(walkToPart.get()))
		{
			worldPosition = walkToPart->getCoordinateFrame().pointToWorldSpace(walkToPoint);
			return true;
		}
		else
		{
			return false;
		}
	}

	G3D::CoordinateFrame Humanoid::getRightArmGrip() const
	{
		G3D::CoordinateFrame cframe;
		cframe.lookAt(G3D::Vector3(0.0f, -1.0f, 0.0f), G3D::Vector3(0.0f, 0.0f, -1.0f));
		cframe.translation = G3D::Vector3(0.0f, -1.0f, 0.0f);

		return cframe;
	}

	PartInstance* Humanoid::findRightArm() const
	{
		return getParent() ? rbx_static_cast<PartInstance*>(getParent()->findFirstChildByName("Right Arm")) : NULL;
	}

	JointInstance* Humanoid::findRightShoulder() const
	{
		PartInstance* torso = getTorso();
		return torso ? rbx_static_cast<JointInstance*>(torso->findFirstChildByName("Right Shoulder")) : NULL;
	}

	void Humanoid::computeForce(const float dt, bool throttling)
	{
		if (currentState.get())
			currentState->onComputeForce(dt);
	}

	void Humanoid::onAncestorChanged(const AncestorChanged& event)
	{
		World* worldInWorkspace = Workspace::getWorldIfInWorkspace(this);
		if (worldInWorkspace != world)
		{
			currentState.reset();
			if (world)
			{
				world->getKernel().removeConnector2ndPass(this);
			}

			world = worldInWorkspace;
			if (world)
			{
				setState(new Running(this));
				world->getKernel().insertConnector2ndPass(this);
			}
		}

		Instance::onAncestorChanged(event);
	}

	float Humanoid::getIntendedRotationAboutYAxis()
	{
		return currentState.get() ? currentState->getIntendedRotationAboutYAxis() : 0.0f;
	}

	Humanoid* Humanoid::modelIsCharacter(const Instance* testModel)
	{
		return testModel ? testModel->findFirstChildOfType<Humanoid>() : NULL;
	}

	Humanoid* Humanoid::getLocalHumanoidFromContext(const Instance* context)
	{
		ModelInstance* character = Network::Players::findLocalCharacter(context);
		return character ? character->findFirstChildOfType<Humanoid>() : NULL;
	}

	void Humanoid::render3dAdorn(Adorn* adorn)
	{
		if (walkMode == CLICK_TO_MOVE)
		{
			if (this == modelIsCharacter(Network::Players::findLocalCharacter(this)) && Workspace::findWorkspace(this))
			{
				G3D::Vector3 worldPosition;
				if (hasWalkToPoint(worldPosition))
					renderWaypoint(adorn, worldPosition);
			}
		}
	}

	PartInstance* Humanoid::getHead() const
	{
		if (!head && getParent())
			head = shared_from_dynamic_cast<PartInstance>(getParent()->findFirstChildByName("Head"));

		return head.get();
	}

	PartInstance* Humanoid::getTorso() const
	{
		if (!torso && getParent())
			torso = shared_from_dynamic_cast<PartInstance>(getParent()->findFirstChildByName("Torso"));

		return torso.get();
	}

	PartInstance* Humanoid::getLeftLeg() const
	{
		if (!leftLeg && getParent())
			leftLeg = shared_from_dynamic_cast<PartInstance>(getParent()->findFirstChildByName("Left Leg"));

		return leftLeg.get();
	}

	PartInstance* Humanoid::getRightLeg() const
	{
		if (!rightLeg && getParent())
			rightLeg = shared_from_dynamic_cast<PartInstance>(getParent()->findFirstChildByName("Right Leg"));

		return rightLeg.get();
	}

	PartInstance* Humanoid::getLeftArm() const
	{
		if (!leftArm && getParent())
			leftArm = shared_from_dynamic_cast<PartInstance>(getParent()->findFirstChildByName("Left Arm"));

		return leftArm.get();
	}

	PartInstance* Humanoid::getRightArm() const
	{
		if (!rightArm && getParent())
			rightArm = shared_from_dynamic_cast<PartInstance>(getParent()->findFirstChildByName("Right Arm"));

		return rightArm.get();
	}

	Primitive* Humanoid::getHeadPrimitive()
	{
		PartInstance* part = getHead();
		return part ? part->getPrimitive() : NULL;
	}

	Primitive* Humanoid::getTorsoPrimitive() const
	{
		PartInstance* part = getTorso();
		return part ? part->getPrimitive() : NULL;
	}

	Primitive* Humanoid::getLeftLegPrimitive()
	{
		PartInstance* part = getLeftLeg();
		return part ? part->getPrimitive() : NULL;
	}

	Primitive* Humanoid::getRightLegPrimitive()
	{
		PartInstance* part = getRightLeg();
		return part ? part->getPrimitive() : NULL;
	}

	Body* Humanoid::getTorsoBody()
	{
		PartInstance* part = getTorso();
		return part ? part->getPrimitive()->getBody() : NULL;
	}

	Body* Humanoid::getRootBody()
	{
		Body* body = getTorsoBody();
		return body ? body->getRoot() : NULL;
	}

	float Humanoid::getTorsoHeading() const
	{
		if (Primitive* primitive = getTorsoPrimitive())
		{
			return Math::getHeading(primitive->getCoordinateFrame().lookVector());
		}
		else
		{
			return 0.0f;
		}
	}

	void Humanoid::checkForJointDeath()
	{
		if (Primitive* headPrimitive = getHeadPrimitive())
		{
			if (Primitive* torsoPrimitive = getTorsoPrimitive())
			{
				for (Joint* current = headPrimitive->getFirstJoint(); current != NULL; current = headPrimitive->getNextJoint(current))
				{
					if (current->otherPrimitive(headPrimitive) == torsoPrimitive)
					{
						hadHeadJoint = true;
						return;
					}
				}
			}
		}

		if (hadHeadJoint)
		{
			propHealth.setValue(this, 0.0f);
		}
	}

	void Humanoid::onEvent(const RunService* source, Stepped event)
	{
		if (currentState.get())
		{
			if (getParent())
			{
				State* prevState = currentState.get();
				PVInstance* parent = static_cast<PVInstance*>(getParent());

				setState(prevState->onStep(event.step, *parent->getTopPVController()));
			}

			if (getTorsoPrimitive())
			{
				getTorsoPrimitive()->setCanSleep(currentState->canSleep());
			}
		}

		checkForJointDeath();

		if (walkTimer > 0)
		{
			walkTimer--;
			if (walkTimer == 0)
				walkMode = DIRECTION_MOVE;
		}
	}

	const G3D::CoordinateFrame Humanoid::getLocation() const
	{
		return getHead() ? getHead()->getCoordinateFrame() : G3D::CoordinateFrame();
	}

	G3D::Vector3 Humanoid::getIntendedMovementVector()
	{
		return getIntendedMovementVector(false);
	}

	G3D::Vector3 Humanoid::updateWalkDirection()
	{
		return getIntendedMovementVector(true);
	}

	void Humanoid::onLocalHumanoidEnteringWorkspace()
	{
		if (Workspace* workspace = ServiceProvider::find<Workspace>(this))
		{
			if (this == modelIsCharacter(Network::Players::findLocalCharacter(this)))
			{
				if (workspace->getCamera()->getCameraType() == Camera::CUSTOM_CAMERA && workspace->getCamera()->getCameraSubject() != this)
				{
					workspace->getCamera()->setCameraSubject(this);
				}

				if (getHead())
					getHead()->setRenderImportance(1.0f);

				if (getLeftLeg())
					getLeftLeg()->setRenderImportance(1.0f);

				if (getRightLeg())
					getRightLeg()->setRenderImportance(1.0f);

				if (getLeftArm())
					getLeftArm()->setRenderImportance(1.0f);

				if (getRightArm())
					getRightArm()->setRenderImportance(1.0f);

				if (getTorso())
					getTorso()->setRenderImportance(1.0f);
			}
		}
	}

	void Humanoid::render2d(Adorn* adorn)
	{
		if (this != modelIsCharacter(Network::Players::findLocalCharacter(this)))
		{
			Workspace* workspace = Workspace::findWorkspace(this);
			if (workspace)
				renderMultiplayer(adorn, workspace->getGCamera());
		}
	}

	static void breakJoints(Instance* instance)
	{
		PartInstance* part = dynamic_cast<PartInstance*>(instance);
		if (!part)
			instance->for_eachChild(&breakJoints);
		else
			part->destroyJoints();
	}

	void Humanoid::onChangedHealth(const Reflection::PropertyDescriptor&)
	{
		health = G3D::clamp(health, 0.0f, maxHealth);

		if (health == 0.0f && !imDead)
		{
			imDead = true;
			setState(new FallingDown(this, Math::inf()));

			if (getParent())
				getParent()->for_eachChild(breakJoints);

			event_Died.fire(this);
		}
	}

	void Humanoid::setState(State* value)
	{
		if (value != currentState.get())
			currentState.reset(value);
	}

	void Humanoid::moveTo(const G3D::Vector3& worldPosition, PartInstance* part)
	{
		if (part)
		{
			G3D::Vector3 local = part->getCoordinateFrame().pointToObjectSpace(worldPosition);

			walkToPoint = local + G3D::Vector3::unitX();
			walkToPart.reset();

			setWalkToPart(part);
			setWalkToPoint(local);
		}
	}

	void Humanoid::moveTo2(G3D::Vector3 worldPosition, boost::shared_ptr<Instance> part)
	{
		PartInstance* p = dynamic_cast<PartInstance*>(part.get());
		if (!p)
			throw std::runtime_error("Argument error: A Part is required");

		moveTo(worldPosition, p);
	}

	void Humanoid::setWalkDirection(const G3D::Vector3& value)
	{
		if (walkDirection != value)
		{
			if (value == G3D::Vector3::zero())
			{
				walkDirection = value;
			}
			else
			{
				walkDirection = G3D::Vector3(value.x, 0.0f, value.z).direction();
				walkMode = DIRECTION_MOVE;
			}

			raisePropertyChanged(propWalkDirection);
		}
	}

	void Humanoid::setWalkRotationalVelocity(const float& value)
	{
		if (walkRotationalVelocity != value)
		{
			walkRotationalVelocity = value;
			raisePropertyChanged(propWalkRotationalVelocity);
		}
	}

	void Humanoid::setWalkToPoint(const G3D::Vector3& value)
	{
		if (walkToPoint != value)
		{
			walkToPoint = value;
			raisePropertyChanged(propWalkToPoint);
		}

		walkMode = (walkMode == HAS_PART) ? CLICK_TO_MOVE : HAS_POINT;
		walkTimer = (walkMode == CLICK_TO_MOVE) ? 240 : 0;
	}

	void Humanoid::setWalkToPart(PartInstance* value)
	{
		if (walkToPart.get() != value)
		{
			walkToPart = shared_from(value);
			raisePropertyChanged(propWalkToPart);
		}

		walkMode = (walkMode == HAS_POINT) ? CLICK_TO_MOVE : HAS_PART;
		walkTimer = (walkMode == CLICK_TO_MOVE) ? 240 : 0;
	}

	void Humanoid::setJump(bool value)
	{
		if (jump != value)
		{
			jump = value;
			raisePropertyChanged(propJump);
		}
	}

	void Humanoid::setSit(bool value)
	{
		if (sit != value)
		{
			sit = value;
			raisePropertyChanged(propSit);
		}
	}

	void Humanoid::setTargetPoint(const G3D::Vector3& value)
	{
		if (value != targetPoint)
		{
			targetPoint = value;
			raisePropertyChanged(propTargetPoint);
		}
	}

	void Humanoid::setLeftLeg(PartInstance* value)
	{
		if (leftLeg.get() != value)
		{
			leftLeg = shared_from(value);
			raisePropertyChanged(propLeftLeg);
		}
	}

	void Humanoid::setRightLeg(PartInstance* value)
	{
		if (rightLeg.get() != value)
		{
			rightLeg = shared_from(value);
			raisePropertyChanged(propRightLeg);
		}
	}

	void Humanoid::setTorso(PartInstance* value)
	{
		if (torso.get() != value)
		{
			torso = shared_from(value);
			raisePropertyChanged(propTorso);
		}
	}

	void Humanoid::onServiceProvider(const ServiceProvider* oldProvider, const ServiceProvider* newProvider)
	{
		Notifier<RunService, Stepped>::disconnect(ServiceProvider::create<RunService>(oldProvider), this);
		
		Instance::onServiceProvider(oldProvider, newProvider);

		Notifier<RunService, Stepped>::connect(ServiceProvider::create<RunService>(newProvider), this);

		if (newProvider && !oldProvider)
			onLocalHumanoidEnteringWorkspace();
	}

	G3D::Vector3 Humanoid::getIntendedMovementVector(bool setWalkMode)
	{
		G3D::Vector3 result = G3D::Vector3::zero();

		if (walkMode == DIRECTION_MOVE)
		{
			result = walkDirection;
		}
		else if (walkMode == CLICK_TO_MOVE)
		{
			PartInstance* torso = getTorso();
			G3D::Vector3 worldPosition;

			if (torso && hasWalkToPoint(worldPosition))
			{
				const G3D::CoordinateFrame& torsoCoord = torso->getCoordinateFrame();
				const G3D::Vector3& torsoPosition = torsoCoord.translation;

				G3D::Vector3 delta;
				delta.x = worldPosition.x - torsoPosition.x;
				delta.z = worldPosition.z - torsoPosition.z;
				delta.y = 0.0f;

				if (delta.magnitude() < 2.0f)
				{
					if (setWalkMode)
						walkMode = DIRECTION_MOVE;

					result = G3D::Vector3::zero();
				}
				else
				{
					result = delta.direction();
				}
			}
		}

		return result;
	}

	static void collectAllDescendantCharacterPrims(boost::shared_ptr<Instance> descendent, std::vector<Primitive*>& primitives)
	{
		if (PartInstance* part = dynamic_cast<PartInstance*>(descendent.get()))
		{
			primitives.push_back(part->getPrimitive());
		}
	}

	void Humanoid::getIgnorePrims(std::vector<const Primitive*>& ignore)
	{
		if (ModelInstance* character = getCharacterFromHumanoid(this))
			character->visitDescendents(boost::bind(&collectAllDescendantCharacterPrims, _1, boost::ref((std::vector<Primitive*>&)ignore)));
	}

	void Humanoid::tellCameraNear(float distance)
	{
		std::vector<Primitive*> primitives;
		if (ModelInstance* character = getCharacterFromHumanoid(this))
			character->visitDescendents(boost::bind(&collectAllDescendantCharacterPrims, _1, boost::ref(primitives)));

		float alphaModifier = 1.0f;
		if (distance < 3.0f)
		{
			alphaModifier = 0.0f;
		}
		else if (distance < 6.0f)
		{
			alphaModifier = 0.5f;
		}

		for (size_t i = 0; i < primitives.size(); i++)
		{
			PartInstance* part = PartInstance::fromPrimitive(primitives[i]);

			if (!dynamic_cast<Tool*>(part->getParent()))
			{
				part->setAlphaModifier(alphaModifier);
			}
		}
	}

	void Humanoid::cameraSetWalkOrientation(float rad, bool noAdjust)
	{
		if (noAdjust)
		{
			setWalkRotationalVelocity(0.0f);
		}
		else
		{
			PartInstance* torso = getTorso();
			Body* body = (torso) ? torso->getPrimitive()->getBody() : NULL;

			if (body)
			{
				if (Body* root = body->getRoot())
				{
					G3D::Vector3 look = root->getPV().position.lookVector();
					look.y = 0.0f;

					look.unitize();

					float lookAng = Math::radWrap(Math::angleToE0(G3D::Vector2(look.z, look.x)));
					float value = Math::radWrap(Math::radWrap(rad) - lookAng);

					if (fabs(value) < 0.1f)
						value = 0.0f;

					setWalkRotationalVelocity(value);
				}
			}
		}
	}
    
	boost::shared_ptr<AutoJoint> newJoint(bool animated)
	{
		if (animated)
		{
			boost::shared_ptr<Motor> m = Creatable<Instance>::create<Motor>();
			m->setMaxVelocity(0.1f);
			return m;
		}
		else
		{
			boost::shared_ptr<Snap> s = Creatable<Instance>::create<Snap>();
			return s;
		}
	}

	void Humanoid::buildJoints()
	{
		ModelInstance* character = getCharacterFromHumanoid(this);
		RBXASSERT(character);

		if (!character)
			return;

		PartInstance* head = getHead();
		PartInstance* torso = getTorso();
		PartInstance* rightArm = getRightArm();
		PartInstance* leftArm = getLeftArm();
		PartInstance* rightLeg = getRightLeg();
		PartInstance* leftLeg = getLeftLeg();

		RBXASSERT(head && torso && rightArm && leftArm && rightLeg && leftLeg);

		if (!torso)
			return;

		head->getPrimitive()->getBody()->setCanThrottle(false);
		torso->getPrimitive()->getBody()->setCanThrottle(false);
		rightArm->getPrimitive()->getBody()->setCanThrottle(false);
		leftArm->getPrimitive()->getBody()->setCanThrottle(false);
		rightLeg->getPrimitive()->getBody()->setCanThrottle(false);
		leftLeg->getPrimitive()->getBody()->setCanThrottle(false);

		boost::shared_ptr<AutoJoint> rightShoulder = newJoint(true);
		boost::shared_ptr<AutoJoint> leftShoulder = newJoint(true);
		boost::shared_ptr<AutoJoint> rightHip = newJoint(true);
		boost::shared_ptr<AutoJoint> leftHip = newJoint(true);
		boost::shared_ptr<AutoJoint> neck = newJoint(false);

		rightShoulder->setName("Right Shoulder");
		leftShoulder->setName("Left Shoulder");
		rightHip->setName("Right Hip");
		leftHip->setName("Left Hip");
		neck->setName("Neck");

		rightShoulder->setPart0(torso);
		leftShoulder->setPart0(torso);
		rightHip->setPart0(torso);
		leftHip->setPart0(torso);
		neck->setPart0(torso);

		rightShoulder->setPart1(rightArm);
		leftShoulder->setPart1(leftArm);
		rightHip->setPart1(rightLeg);
		leftHip->setPart1(leftLeg);
		neck->setPart1(head);

		G3D::Matrix3 xPos = normalIdToMatrix3(NORM_X);
		G3D::Matrix3 xNeg = normalIdToMatrix3(NORM_X_NEG);
		G3D::Matrix3 yPos = normalIdToMatrix3(NORM_Y);

		G3D::CoordinateFrame rightShoulderP(xPos, G3D::Vector3(1.0f, 0.5f, 0.0f));
		G3D::CoordinateFrame leftShoulderP(xNeg, G3D::Vector3(-1.0f, 0.5f, 0.0f));
		G3D::CoordinateFrame rightHipP(xPos, G3D::Vector3(1.0f, -1.0f, 0.0f));
		G3D::CoordinateFrame leftHipP(xNeg, G3D::Vector3(-1.0f, -1.0f, 0.0f));
		G3D::CoordinateFrame neckP(yPos, G3D::Vector3(0.0f, 1.0f, 0.0f));

		G3D::CoordinateFrame rightArmP(xPos, G3D::Vector3(-0.5f, 0.5f, 0.0f));
		G3D::CoordinateFrame leftArmP(xNeg, G3D::Vector3(0.5f, 0.5f, 0.0f));
		G3D::CoordinateFrame rightLegP(xPos, G3D::Vector3(0.5f, 1.0f, 0.0f));
		G3D::CoordinateFrame leftLegP(xNeg, G3D::Vector3(-0.5f, 1.0f, 0.0f));
		G3D::CoordinateFrame headP(yPos, G3D::Vector3(0.0f, -0.5f, 0.0f));

		rightShoulder->setC0(rightShoulderP);
		leftShoulder->setC0(leftShoulderP);
		rightHip->setC0(rightHipP);
		leftHip->setC0(leftHipP);
		neck->setC0(neckP);

		rightShoulder->setC1(rightArmP);
		leftShoulder->setC1(leftArmP);
		rightHip->setC1(rightLegP);
		leftHip->setC1(leftLegP);
		neck->setC1(headP);

		rightShoulder->setParent(torso);
		leftShoulder->setParent(torso);
		rightHip->setParent(torso);
		leftHip->setParent(torso);
		neck->setParent(torso);
	}

	void Humanoid::renderMultiplayer(Adorn* adorn, const G3D::GCamera& camera)
	{
		if (getHead())
		{
			G3D::Vector3 aboveHead = head->getCoordinateFrame().translation;
			aboveHead.y += 1.5f;

			G3D::Vector3 screenLoc = camera.project(aboveHead, adorn->getViewport());

			float distance = (camera.getCoordinateFrame().translation - aboveHead).magnitude();
			if (distance < 100.0f)
			{
				int fontSize = 8;
				if (distance < 20.0f)
				{
					fontSize = 12;
				}
				else if (distance < 50.0f)
				{
					fontSize = 10;
				}

				Teams* teams = ServiceProvider::find<Teams>(this);
				G3D::Color3 nameTagColor = teams ? teams->getTeamColorForHumanoid(this) : G3D::Color3::white();

				adorn->drawFont2D(getParent()->getName(), screenLoc.xy(), fontSize, nameTagColor, G3D::Color3::black(), Adorn::XALIGN_CENTER, Adorn::YALIGN_BOTTOM, Adorn::PROPORTIONAL_SPACING);

				const float width = fontSize * 4;
				const float height = fontSize / 2;

				G3D::Vector2 topLeft(screenLoc.x - width * 0.5f, screenLoc.y);
				G3D::Vector2 bottomRight = topLeft + G3D::Vector2(width, height);

				Rect greenRect(topLeft, G3D::Vector2(topLeft.x + width * relativeHealth(), bottomRight.y));
				Rect redRect(G3D::Vector2(greenRect.high.x, topLeft.y), bottomRight);

				adorn->rect2d(greenRect.toRect2D(), Color::lightGreen());
				adorn->rect2d(redRect.toRect2D(), G3D::Color3::red());
			}
		}
	}
}
