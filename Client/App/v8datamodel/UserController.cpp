#include "v8datamodel/PVInstance.h"
#include "v8datamodel/UserController.h"
#include "humanoid/Humanoid.h"
#include "util/Math.h"
#include "Network/Players.h"

namespace RBX
{

	char* sControllerService = "ControllerService";

#pragma warning (push)
#pragma warning (disable : 4355) // warning C4355: 'this' : used in base member initializer list

	ControllerService::ControllerService()
		: playerController(NULL),
		  hardwareDevice(NULL),
		  keyboardPrimaryController(new KeyboardPrimaryController(this)),
		  keyboardSecondaryController(new KeyboardSecondaryController(this)),
		  nullController(new NullController)
	{
	}

#pragma warning (pop)

	G3D::ReferenceCountedPointer<Controller> ControllerService::getController(Controller::ControllerType type, const PVInstance* controlledInstance)
	{
		switch (type)
		{
		case Controller::PLAYER_CONTROLLER:
			return new PlayerController(this, controlledInstance);

		case Controller::PRIMARY_CONTROLLER:
			return keyboardPrimaryController;

		case Controller::SECONDARY_CONTROLLER:
			return keyboardSecondaryController;

		case Controller::AI_CHASE_CONTROLLER:
			return new AIChaseController(controlledInstance);

		case Controller::AI_FLEE_CONTROLLER:
			return new AIFleeController(controlledInstance);

		default:
			return nullController;
		}
	}

	float KeyboardPrimaryController::getValue(Controller::InputType inputType) const
	{
		if (!getHardwareDevice())
			return 0.0f;

		switch (inputType)
		{
		case Controller::UP_DOWN_INPUT:
			return getHardwareDevice()->keyDown(SDLK_SPACE) ? 1.0f : 0.0f;

		case Controller::BUTTON_1_INPUT:
			return getHardwareDevice()->keyDown(SDLK_1) ? 1.0f : 0.0f;

		case Controller::BUTTON_2_INPUT:
			return getHardwareDevice()->keyDown(SDLK_2) ? 1.0f : 0.0f;

		case Controller::BUTTON_3_INPUT:
			return getHardwareDevice()->keyDown(SDLK_3) ? 1.0f : 0.0f;

		case Controller::BUTTON_4_INPUT:
			return getHardwareDevice()->keyDown(SDLK_4) ? 1.0f : 0.0f;

		case Controller::BUTTON_3_4_INPUT:
			if (getHardwareDevice()->keyDown(SDLK_3))
				return 1.0f;

			if (getHardwareDevice()->keyDown(SDLK_4))
				return -1.0f;

			return 0.0f;
		}

		if (getHardwareDevice()->altKeyDown())
			return 0.0f;

		if (getHardwareDevice()->ctrlKeyDown())
			return 0.0f;

		bool F = getHardwareDevice()->keyDown(SDLK_u);
		bool B = getHardwareDevice()->keyDown(SDLK_j);
		bool L = getHardwareDevice()->keyDown(SDLK_h);
		bool R = getHardwareDevice()->keyDown(SDLK_k);

		switch (inputType)
		{
		case Controller::RIGHT_LEFT_INPUT:
			if (L)
				return 1.0f;

			if (R)
				return -1.0f;

			return 0.0f;

		case Controller::BACK_FORWARD_INPUT:
			if (F)
				return 1.0f;

			if (B)
				return -1.0f;

			return 0.0f;

		case Controller::LEFT_TRACK_INPUT:
			if ((F && !L) || (R && !B) || (F && R))
				return 1.0f;

			if ((B && !R) || (L && !F) || (B && L))
				return -1.0f;
			
			return 0.0f;

		case Controller::RIGHT_TRACK_INPUT:
			if ((F && !R) || (L && !B) || (F && L))
				return 1.0f;

			if ((B && !L) || (R && !F) || (B && R))
				return -1.0f;
			
			return 0.0f;
		}

		return 0.0f;
	}

	float KeyboardSecondaryController::getValue(Controller::InputType inputType) const
	{
		if (!getHardwareDevice())
			return 0.0f;

		if (inputType != Controller::UP_DOWN_INPUT)
		{
			if (getHardwareDevice()->altKeyDown())
				return 0.0f;

			if (getHardwareDevice()->ctrlKeyDown())
				return 0.0f;

			bool F = getHardwareDevice()->keyDown(SDLK_w);
			bool B = getHardwareDevice()->keyDown(SDLK_s);
			bool L = getHardwareDevice()->keyDown(SDLK_a);
			bool R = getHardwareDevice()->keyDown(SDLK_d);

			switch (inputType)
			{
			case Controller::RIGHT_LEFT_INPUT:
				if (L)
					return 1.0f;

				if (R)
					return -1.0f;

				return 0.0f;

			case Controller::BACK_FORWARD_INPUT:
				if (F)
					return 1.0f;

				if (B)
					return -1.0f;

				return 0.0f;

			case Controller::LEFT_TRACK_INPUT:
				if ((F && !L) || (R && !B) || (F && R))
					return 1.0f;

				if ((B && !R) || (L && !F) || (B && L))
					return -1.0f;
				
				return 0.0f;

			case Controller::RIGHT_TRACK_INPUT:
				if ((F && !R) || (L && !B) || (F && L))
					return 1.0f;

				if ((B && !L) || (R && !F) || (B && R))
					return -1.0f;
				
				return 0.0f;
			}

			return 0.0f;
		}
		else
		{
			return getHardwareDevice()->keyDown(SDLK_RSHIFT) ? 1.0f : 0.0f;
		}
	}

	AIController::AIController(const PVInstance* controlledInstance)
		: SteppingController(controlledInstance),
		  retargetTime(0.0f)
	{
		for (int i = 0; i < Controller::NUM_INPUT_TYPES; i++)
		{
			buffer[i] = 0.0f;
		}

		buffer[Controller::CONSTANT_INPUT] = 1.0f;
	}

	AIController::~AIController() {}

	float AIController::getValue(Controller::InputType inputType) const
	{
		return buffer[inputType];
	}

	void AIController::chaseTarget(const G3D::Vector3& localChasePoint)
	{
		float chaseAngle = atan2f(-localChasePoint.x, -localChasePoint.z);
		float leftInput, rightInput;

		if (chaseAngle > Math::pi() * 144.0f/360.0f)
		{
			leftInput = -0.9f;
			rightInput = 0.9f;
		}
		else if (chaseAngle < Math::pi() * -144.0f/360.0f)
		{
			leftInput = 0.9f;
			rightInput = -0.9f;
		}
		else if (chaseAngle > Math::pi() * 54.0/360.0)
		{
			leftInput = 0.0f;
			rightInput = 0.9f;
		}
		else if (chaseAngle < Math::pi() * -54.0/360.0)
		{
			leftInput = 0.9f;
			rightInput = 0.0f;
		}
		else
		{
			leftInput = 0.9f;
			rightInput = 0.9f;
		}

		buffer[Controller::LEFT_TRACK_INPUT] = leftInput;
		buffer[Controller::RIGHT_TRACK_INPUT] = rightInput;
		buffer[Controller::RIGHT_LEFT_INPUT] = chaseAngle * (1.0f/Math::pi());
		buffer[Controller::BACK_FORWARD_INPUT] = localChasePoint.z < 0.0f ? 0.9f : 0.0f;
	}

	G3D::Vector3 AIController::getLocalTargetPosition() const
	{
		G3D::Vector3 result;

		boost::shared_ptr<const PVInstance> lockPV = controlledInstance.lock();
		boost::shared_ptr<const PVInstance> lockTarget = target.lock();

		RBXASSERT(lockPV);

		if (lockPV && lockTarget)
		{
			G3D::CoordinateFrame controlledCoord = lockPV->getLocation();
			G3D::Vector3 targetLoc = lockTarget->getLocation().translation;

			result = controlledCoord.pointToObjectSpace(targetLoc);
		}
		
		return result;
	}

	void AIController::updateTarget(Controller::ControllerType excludeType, float time)
	{
		if (time < retargetTime)
			return;

		retargetTime = time + G3D::uniformRandom(1.0f, 3.0f);

		boost::shared_ptr<const PVInstance> pvLock = controlledInstance.lock();
		if (!pvLock)
			return;

		const PVInstance* pvRoot = pvLock->getTypedRoot<PVInstance>();
		if (!pvRoot)
			return;

		float bestDistance = 1e+20f;
		G3D::CoordinateFrame controlledCoord = pvLock->getLocation();

		for (size_t i = 0; i < pvRoot->numChildren(); i++)
		{
			const PVInstance* current = pvRoot->queryTypedChild<PVInstance>((int)i);

			if (current && current != pvLock.get() && current->isChaseable() &&
				current->getTopPVController()->getControllerType() != excludeType)
			{
				float distance = (current->getLocation().translation - controlledCoord.translation).magnitude();
				if (distance < bestDistance)
				{
					bestDistance = distance;
					target = shared_from(current);
				}
			}
		}
	}

	void AIChaseController::updateBuffer(float time)
	{
		updateTarget(Controller::AI_CHASE_CONTROLLER, time);

		if (!target.expired())
		{
			chaseTarget(getLocalTargetPosition());
		}
		else
		{
			buffer[Controller::LEFT_TRACK_INPUT] = -1.0f;
			buffer[Controller::RIGHT_TRACK_INPUT] = 1.0f;
			buffer[Controller::RIGHT_LEFT_INPUT] = 1.0f;
		}
	}

	void AIFleeController::updateBuffer(float time)
	{
		updateTarget(Controller::AI_FLEE_CONTROLLER, time);

		if (!target.expired())
		{
			chaseTarget(-getLocalTargetPosition());
		}
	}

	SteppingController::SteppingController(const PVInstance* _controlledInstance)
		: runService(shared_from(ServiceProvider::create<RunService>(_controlledInstance))),
		  controlledInstance(shared_from(_controlledInstance))
	{
		Notifier<RunService, Heartbeat>::connect(runService, this);
	}

	SteppingController::~SteppingController()
	{
		Notifier<RunService, Heartbeat>::disconnect(runService, this);
	}

	PlayerController::PlayerController(ControllerService* _controllerService, const PVInstance* _controlledInstance)
		: SteppingController(_controlledInstance),
		  controllerService(shared_from(_controllerService)),
		  stepsRotating(0)
	{
	}

	const UserInputBase* PlayerController::getHardwareDevice() const
	{
		RBXASSERT(!controllerService.expired());
		return controllerService.expired() ? NULL : controllerService.lock()->getHardwareDevice();
	}

	void PlayerController::onEvent(const RunService* source, Heartbeat event)
	{
		const UserInputBase* device = getHardwareDevice();
		Humanoid* localHumanoid = NULL;

		const PVInstance* pvLock = controlledInstance.lock().get();
		ModelInstance* localCharacter = Network::Players::findLocalCharacter(pvLock);

		if (pvLock == localCharacter)
			localHumanoid = Humanoid::modelIsCharacter(localCharacter);

		Workspace* workspace = ServiceProvider::find<Workspace>(localCharacter);

		if (!device)
			return;

		if (!localHumanoid)
			return;

		if (!workspace)
			return;

		Camera* camera = workspace->getCamera();
		RBXASSERT(camera);

		bool F = device->keyDown(SDLK_UP);
		bool B = device->keyDown(SDLK_DOWN);
		bool L = device->keyDown(SDLK_LEFT);
		bool R = device->keyDown(SDLK_RIGHT);

		bool Ffp = device->keyDown(SDLK_w);
		bool Bfp = device->keyDown(SDLK_s);
		bool Rfp = device->keyDown(SDLK_d);
		bool Lfp = device->keyDown(SDLK_a);

		bool Space = device->keyDown(SDLK_SPACE);

		if (F || B || L || R)
		{
			if (L || R)
			{
				float leftRight;

				if (L)
					leftRight = 0.06f;
				else if (R)
					leftRight = -0.06f;

				camera->panRadians(leftRight * event.step * 30.0f);
				stepsRotating++;
			}
			else
			{
				stepsRotating = 0;
			}

			float backForward;

			if (F)
				backForward = 1.0f;
			else if (B)
				backForward = -1.0f;
			else
				backForward = 0.0f;

			G3D::Vector3 look = camera->getCameraCoordinateFrame().lookVector();
			look.y = 0.0f;
			look.unitize();

			localHumanoid->setWalkDirection(backForward * G3D::Vector3(look.x, 0.0f, look.z));
		}
		else if (Ffp || Bfp || Lfp || Rfp)
		{
			float backForward;

			if (Ffp)
				backForward = 1.0f;
			else if (Bfp)
				backForward = -1.0f;
			else
				backForward = 0.0f;

			float moveForward;

			if (Lfp)
				moveForward = 1.0f;
			else if (Rfp)
				moveForward = -1.0f;
			else
				moveForward = 0.0f;

			G3D::Vector3 look = camera->getCameraCoordinateFrame().lookVector();
			look.y = 0.0f;
			look.unitize();

			G3D::Vector3 move = 
				moveForward * G3D::Vector3(look.z, 0.0f, -look.x) + 
				backForward * G3D::Vector3(look.x, 0.0f,  look.z);

			if (move.squaredMagnitude() > 1.0f)
				move.unitize();

			localHumanoid->setWalkDirection(move);
		}
		else
		{
			localHumanoid->setWalkDirection(G3D::Vector3::zero());
		}

		if (Space)
			localHumanoid->setJump(true);
	}
}
