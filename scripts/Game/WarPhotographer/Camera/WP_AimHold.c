// War Photographer: keeps the raised camera at the photographer's eye when he looks up or down.
// Owned by: Camera.
//
// The camera borrows the pistol's animations. Its hold poses (WP_Camera_FaceADS_*, PR 16) put the eyepiece 3 cm in
// front of the right eye with a level view. Up/down aiming is a separate layer on top, and the camera still uses the
// pistol's (Locomotion.<stance>ADS.AimSpace and friends in WP_Camera_Player.asi). That layer swings the arms about the
// shoulders, not about the eye, so the camera leaves the face: PR 16 measured about 11 cm at 30 degrees up and 14 cm at
// 30 degrees down.
//
// Until the camera has an aiming layer of its own (Dan's animations, see docs/CAMERA.md "Looking up and down"), this
// puts it back by script. Every frame while raised it measures the eyepiece against the spot in front of the right eye
// bone and moves the held camera by the difference through the character's weapon IK translation
// (CharacterInputContext.SetWeaponIKTranslation, the same channel the engine moves a weapon by); the hands follow the
// camera by IK. It is a closed loop, so it needs no table per pitch or stance, also takes out the sideways drift while
// the body catches up with a turn, and stops moving anything once an aiming layer keeps the camera at the eye by itself
// (the error stays inside the dead band).
//
// Runs on every machine that draws the character (the owner and proxies), from replicated aim and pose, so it sends
// nothing over the network. Not on a dedicated server: nothing there looks at the pose.

//! Axes the engine's weapon IK translation is in (WP_Settings.m_eAimHoldSpace).
enum WP_EAimHoldSpace
{
	CAMERA,		//!< the held camera's own axes: x right, y up, z along the view
	CHARACTER	//!< the character's axes: x right, y up, z forward
}

class WP_AimHold
{
	//! Bone the eyepiece is held in front of (the hold poses use the same one).
	static const string EYE_BONE = "rightEye";
	protected static const float SATURATED_GIVE_UP_TIME = 0.75;

	//! Correction in the translation's space (WP_EAimHoldSpace), in metres.
	protected vector m_vOffset;
	//! What the engine had in the translation before ours was added, and what we wrote last.
	protected vector m_vBase;
	protected vector m_vWritten;
	//! We have written a translation that still has to be taken back off.
	protected bool m_bActive;
	protected CharacterControllerComponent m_ActiveController;
	//! Seconds the correction has sat at its limit. If that goes on, the axes are wrong (it pushes the camera further
	//! away instead of back): give up until the camera is lowered, rather than hold it 25 cm off the face.
	protected float m_fSaturatedTime;
	protected bool m_bGaveUp;

	//! Last measurement: target minus eyepiece, in world space.
	protected vector m_vLastError;
	protected bool m_bHasMeasurement;

	//------------------------------------------------------------------------------------------------
	//! Where the eyepiece is and where it should be (in front of the right eye, along the camera's view), in world
	//! space. False if there is no character or it has no eye bone.
	static bool Measure(IEntity character, IEntity camera, out vector eyepiece, out vector target)
	{
		if (!character || !camera)
			return false;

		Animation anim = character.GetAnimation();
		if (!anim)
			return false;

		TNodeId eyeBone = anim.GetBoneIndex(EYE_BONE);
		if (eyeBone < 0)
			return false;

		vector bone[4];
		if (!anim.GetBoneMatrix(eyeBone, bone))
			return false;

		vector cameraMat[4];
		camera.GetWorldTransform(cameraMat);

		WP_Settings settings = WP_Settings.Get();
		eyepiece = settings.m_vAimHoldEyepiece.Multiply4(cameraMat);
		target = character.CoordToParent(bone[3]) + cameraMat[2] * settings.m_fAimHoldEyeGap;
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! How far the eyepiece is from its spot in front of the eye, in metres (-1 if it can't be measured).
	static float MeasureGap(IEntity character, IEntity camera)
	{
		vector eyepiece;
		vector target;
		if (!Measure(character, camera, eyepiece, target))
			return -1;

		return vector.Distance(eyepiece, target);
	}

	//------------------------------------------------------------------------------------------------
	//! A world-space vector in the axes of the weapon IK translation (WP_Settings.m_eAimHoldSpace), times the axis gains.
	static vector ToTranslationSpace(vector world, IEntity camera, IEntity character)
	{
		WP_Settings settings = WP_Settings.Get();
		vector local;
		if (settings.m_eAimHoldSpace == WP_EAimHoldSpace.CHARACTER)
		{
			local = character.VectorToLocal(world);
		}
		else
		{
			vector cameraMat[4];
			camera.GetWorldTransform(cameraMat);
			vector axes[3];
			axes[0] = cameraMat[0];
			axes[1] = cameraMat[1];
			axes[2] = cameraMat[2];
			local = world.InvMultiply3(axes);
		}

		vector gain = settings.m_vAimHoldAxisGain;
		return Vector(local[0] * gain[0], local[1] * gain[1], local[2] * gain[2]);
	}

	//------------------------------------------------------------------------------------------------
	//! Once a frame from WP_CameraComponent.EOnFrame, on every machine.
	void Update(IEntity camera, IEntity character, CharacterControllerComponent controller, bool raised, float timeSlice)
	{
		CharacterInputContext input;
		if (controller)
			input = controller.GetInputContext();

		m_bHasMeasurement = false;
		if (!raised)
			m_bGaveUp = false;

		if (!raised || !input || m_bGaveUp || !IsWanted(character))
		{
			Release();
			return;
		}

		vector eyepiece;
		vector target;
		if (!Measure(character, camera, eyepiece, target))
		{
			Release();
			return;
		}

		m_bHasMeasurement = true;
		m_vLastError = target - eyepiece;

		// Another character (the camera changed hands): take ours off the old one first
		if (m_bActive && m_ActiveController != controller)
			Release();

		WP_Settings settings = WP_Settings.Get();
		if (m_vLastError.Length() > settings.m_fAimHoldDeadBand)
		{
			// Close the gap over about m_fAimHoldResponse seconds
			float follow = 1;
			if (settings.m_fAimHoldResponse > 0)
				follow = Math.Clamp(timeSlice / settings.m_fAimHoldResponse, 0, 1);

			m_vOffset = m_vOffset + ToTranslationSpace(m_vLastError, camera, character) * follow;
			float length = m_vOffset.Length();
			if (length > settings.m_fAimHoldMaxOffset)
				m_vOffset = m_vOffset * (settings.m_fAimHoldMaxOffset / length);
		}

		if (m_vOffset.Length() >= settings.m_fAimHoldMaxOffset * 0.99)
			m_fSaturatedTime += timeSlice;
		else
			m_fSaturatedTime = 0;

		if (m_fSaturatedTime > SATURATED_GIVE_UP_TIME)
		{
			WP_Log.Warning(string.Format("Camera at the eye: the correction ran to its limit with the eyepiece still %1 m off, so it is off until the camera is lowered. Check WP_Settings.m_eAimHoldSpace and m_vAimHoldAxisGain (self-test -wpSelfTestAimHold).", m_vLastError.Length()));
			m_bGaveUp = true;
			Release();
			return;
		}

		Write(controller, input);
	}

	//------------------------------------------------------------------------------------------------
	//! Whether this machine corrects this character (WP_Settings: on, self, others; never on a dedicated server).
	protected bool IsWanted(IEntity character)
	{
		WP_Settings settings = WP_Settings.Get();
		if (!settings.m_bAimHoldEnabled || !character)
			return false;

		if (Replication.IsRunning() && RplSession.Mode() == RplMode.Dedicated)
			return false;

		if (character == SCR_PlayerController.GetLocalControlledEntity())
			return settings.m_bAimHoldOnSelf;

		return settings.m_bAimHoldOnOthers;
	}

	//------------------------------------------------------------------------------------------------
	protected void Write(CharacterControllerComponent controller, CharacterInputContext input)
	{
		// The engine may set the translation itself, every frame or now and then. Whatever it set since our last
		// write is its own value: keep it and add ours on top.
		vector current = input.GetWeaponIKTranslation();
		if (!m_bActive || vector.DistanceSq(current, m_vWritten) > 0.000001)
			m_vBase = current;

		m_vWritten = m_vBase + m_vOffset;
		input.SetWeaponIKTranslation(m_vWritten);
		m_bActive = true;
		m_ActiveController = controller;
	}

	//------------------------------------------------------------------------------------------------
	//! Take the correction off (camera lowered, put away, or the correction turned off). The lowering animation
	//! hides the jump.
	void Release()
	{
		CharacterInputContext input;
		if (m_bActive && m_ActiveController)
			input = m_ActiveController.GetInputContext();

		if (input && vector.DistanceSq(input.GetWeaponIKTranslation(), m_vWritten) <= 0.000001)
			input.SetWeaponIKTranslation(m_vBase);

		m_bActive = false;
		m_ActiveController = null;
		m_vOffset = vector.Zero;
		m_fSaturatedTime = 0;
	}

	//------------------------------------------------------------------------------------------------
	//! The correction now (translation space, metres).
	vector GetOffset()
	{
		return m_vOffset;
	}

	//------------------------------------------------------------------------------------------------
	//! Target minus eyepiece at the last update, in world space. False if nothing was measured (not raised, no eye bone).
	bool GetLastError(out vector error)
	{
		error = m_vLastError;
		return m_bHasMeasurement;
	}

	//------------------------------------------------------------------------------------------------
	//! The correction ran to its limit and is off until the camera is lowered (wrong axes in WP_Settings).
	bool HasGivenUp()
	{
		return m_bGaveUp;
	}

	//------------------------------------------------------------------------------------------------
	//! What the engine had in the translation under ours, the last time we wrote.
	vector GetEngineBase()
	{
		return m_vBase;
	}
}
