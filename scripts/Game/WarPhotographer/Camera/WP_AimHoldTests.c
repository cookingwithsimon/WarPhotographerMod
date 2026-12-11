// War Photographer: in-game check that the raised camera stays at the eye when the photographer looks up or down
// (WP_AimHold). Diag builds only, with -wpSelfTestAimHold; WP_SelfTest starts it once the camera is raised and gets
// control back through WP_SelfTest.AimHoldDone.
// Owned by: Camera.
//
// 1. Calibration, standing at 30 degrees up with the correction off: push the weapon IK translation 5 cm along each
//    axis in turn and see where the eyepiece goes. That says which axes the engine uses (WP_EAimHoldSpace) and the
//    sign of each, and whether the translation moves the camera at all. The best fit is used for the rest of the run
//    and printed, to copy into WP_Settings if it differs from the defaults.
// 2. Sweep: standing from 60 down to 60 up, crouched and prone, each with the correction off and then on. Prints the
//    gap between the eyepiece and its spot 3 cm in front of the right eye, and takes a side-on screenshot of the
//    steep ones (aimhold_<stance>_<pitch>_<off|on>.bmp in $profile:WarPhotographer).
// 3. First person: how far the correction moves the player's own view at 30 up and down (for the PC tester to judge).
//
// The same gap figures are how to check Dan's aiming animations once they are in: with them, "off" should already be
// under 2 cm (docs/CAMERA.md "Looking up and down").

#ifdef ENABLE_DIAG
class WP_AimHoldTests
{
	protected static ref WP_AimHoldTests s_Test;

	//! A gap this small with the correction on passes, in metres.
	protected static const float PASS_GAP = 0.02;
	//! Size of each calibration push, in metres.
	protected static const float PROBE = 0.05;
	protected static const int SETTLE_MS = 1500;

	protected IEntity m_Character;
	protected WP_CameraComponent m_Camera;
	protected CameraBase m_SideCamera;
	protected int m_iFailures;

	//! What the per-frame tick holds the character at.
	protected ECharacterStance m_eStance = ECharacterStance.STAND;
	protected float m_fPitch;
	protected bool m_bSideView = true;
	//! Calibration push (translation space unknown, so written raw), and the engine's value under it.
	protected bool m_bProbing;
	protected vector m_vProbe;
	protected vector m_vProbeBase;

	//! Calibration: eyepiece positions with no push and with a push along x, y, z.
	protected vector m_vRest;
	protected vector m_vRestCamera[4];
	protected ref array<vector> m_aPushed = {};

	//! Sweep plan: stance and pitch per sample; the index of the one running.
	protected ref array<int> m_aStances = {};
	protected ref array<float> m_aPitches = {};
	protected int m_iSample;
	protected float m_fGapOff;
	protected int m_iWaits;

	//! Settings the run changes, to put back.
	protected bool m_bWasEnabled;
	protected WP_EAimHoldSpace m_eWasSpace;
	protected vector m_vWasGain;

	//------------------------------------------------------------------------------------------------
	static void Start(IEntity character, WP_CameraComponent camera)
	{
		s_Test = new WP_AimHoldTests();
		s_Test.m_Character = character;
		s_Test.m_Camera = camera;
		s_Test.Begin();
	}

	//------------------------------------------------------------------------------------------------
	protected bool Check(bool ok, string what)
	{
		if (ok)
		{
			Print("[WarPhotographer] SELFTEST PASS aim hold: " + what, LogLevel.NORMAL);
		}
		else
		{
			Print("[WarPhotographer] SELFTEST FAIL aim hold: " + what, LogLevel.ERROR);
			m_iFailures++;
		}

		return ok;
	}

	//------------------------------------------------------------------------------------------------
	protected void Info(string what)
	{
		Print("[WarPhotographer] SELFTEST aim hold: " + what, LogLevel.NORMAL);
	}

	//------------------------------------------------------------------------------------------------
	protected CharacterControllerComponent GetController()
	{
		if (!m_Character)
			return null;

		return CharacterControllerComponent.Cast(m_Character.FindComponent(CharacterControllerComponent));
	}

	//------------------------------------------------------------------------------------------------
	protected static string Cm(float metres)
	{
		return (metres * 100).ToString(-1, 1) + " cm";
	}

	//------------------------------------------------------------------------------------------------
	protected void Begin()
	{
		if (!m_Character || !m_Camera || !GetController())
		{
			Check(false, "photographer with a camera to test");
			Finish();
			return;
		}

		WP_Settings settings = WP_Settings.Get();
		m_bWasEnabled = settings.m_bAimHoldEnabled;
		m_eWasSpace = settings.m_eAimHoldSpace;
		m_vWasGain = settings.m_vAimHoldAxisGain;

		vector eyepiece;
		vector target;
		Check(WP_AimHold.Measure(m_Character, m_Camera.GetOwner(), eyepiece, target), "the character has the " + WP_AimHold.EYE_BONE + " bone");

		m_SideCamera = CameraBase.Cast(GetGame().SpawnEntity(CameraBase, GetGame().GetWorld()));
		if (m_SideCamera)
		{
			m_SideCamera.SetVerticalFOV(40);
			GetGame().GetCameraManager().SetCamera(m_SideCamera);
		}

		GetGame().GetCallqueue().CallLater(Tick, 0, true);

		// Calibration: standing, 30 degrees up, correction off
		settings.m_bAimHoldEnabled = false;
		m_eStance = ECharacterStance.STAND;
		m_fPitch = 30;
		m_iWaits = 0;
		WaitReady("Probe", 3000);
	}

	//------------------------------------------------------------------------------------------------
	//! Every frame: hold the stance, the camera up, the view pitch, the calibration push and the side camera.
	protected void Tick()
	{
		CharacterControllerComponent controller = GetController();
		if (!controller)
			return;

		controller.SetDisableViewControls(true);
		controller.SetMovement(0, vector.Zero);
		controller.SetWantedLeaning(0);
		controller.GetInputContext().SetAimingAngles(Vector(0, m_fPitch * Math.DEG2RAD, 0));

		if (controller.GetStance() != m_eStance && !controller.IsChangingStance())
		{
			if (m_eStance == ECharacterStance.STAND)
			{
				controller.SetStanceChange(ECharacterStanceChange.STANCECHANGE_TOERECTED);
			}
			else if (m_eStance == ECharacterStance.CROUCH)
			{
				controller.SetStanceChange(ECharacterStanceChange.STANCECHANGE_TOCROUCH);
			}
			else
			{
				// Lying down with the camera up is refused, so lower it first
				controller.SetWeaponADS(false);
				if (controller.CanChangeStance(ECharacterStanceChange.STANCECHANGE_TOPRONE))
					controller.SetStanceChange(ECharacterStanceChange.STANCECHANGE_TOPRONE);
			}
		}
		else if (controller.GetStance() == m_eStance && !controller.IsChangingStance() && !controller.IsWeaponADS())
		{
			controller.SetWeaponADS(true);
		}

		if (m_bProbing)
			controller.GetInputContext().SetWeaponIKTranslation(m_vProbeBase + m_vProbe);

		ApplyMechanismProbe();

		PlaceSideCamera();
	}

	//------------------------------------------------------------------------------------------------
	//! Side on from the right, level with the head, so up and down show as the camera leaving the face.
	protected void PlaceSideCamera()
	{
		if (!m_SideCamera || !m_bSideView)
			return;

		Animation anim = m_Character.GetAnimation();
		vector bone[4];
		if (!anim.GetBoneMatrix(anim.GetBoneIndex("Head"), bone))
			return;

		vector head = m_Character.CoordToParent(bone[3]);
		vector body[4];
		m_Character.GetWorldTransform(body);
		vector from = head + body[0] * 1.4 + body[2] * 0.3 + "0 0.05 0";
		vector look[4];
		Math3D.DirectionAndUpMatrix((head - from).Normalized(), "0 1 0", look);
		look[3] = from;
		m_SideCamera.SetWorldTransform(look);
	}

	//------------------------------------------------------------------------------------------------
	//! Wait for the stance and the raised camera, then settleMs more, then call next (a method name on this class).
	protected void WaitReady(string next, int settleMs)
	{
		CharacterControllerComponent controller = GetController();
		bool ready = controller && controller.GetStance() == m_eStance && !controller.IsChangingStance() && controller.IsWeaponADS();
		if (!ready && m_iWaits < 40)
		{
			m_iWaits++;
			GetGame().GetCallqueue().CallLater(WaitReady, 250, false, next, settleMs);
			return;
		}

		if (!ready)
			Info(string.Format("not ready after 10 s (stance %1, wanted %2, raised %3), measuring anyway", controller.GetStance(), m_eStance, controller.IsWeaponADS()));

		m_iWaits = 0;
		GetGame().GetCallqueue().CallLater(Dispatch, settleMs, false, next);
	}

	//------------------------------------------------------------------------------------------------
	protected void Dispatch(string next)
	{
		if (next == "Probe")
			ProbeStart();
		else if (next == "CalibrateRest")
			CalibrateRest();
		else if (next == "SampleOff")
			SampleOff();
		else if (next == "FirstPerson")
			FirstPersonOff(30);
	}

	//------------------------------------------------------------------------------------------------
	protected vector Eyepiece()
	{
		vector eyepiece;
		vector target;
		WP_AimHold.Measure(m_Character, m_Camera.GetOwner(), eyepiece, target);
		return eyepiece;
	}

	//------------------------------------------------------------------------------------------------
	// 0. Which script hooks move the camera at all (run 1 of PR 43: the weapon IK translation reads back but the
	// camera moved 0.13 of 3 cm per cm pushed, so it is ignored). Each probe pushes for PROBE_MS every frame and
	// reports how far the eyepiece, the right hand and the head moved, in the character's axes.
	//------------------------------------------------------------------------------------------------
	protected static const int PROBE_MS = 1200;
	protected static const string HAND_IK_BONE = "RightHand_IK_Target";

	//! Probe list: kind (1 IK target, 2 SetBone, 3 SetAnimAimY), and two strings (binding and bone, or bone).
	protected ref array<int> m_aProbeKinds = {};
	protected ref array<string> m_aProbeA = {};
	protected ref array<string> m_aProbeB = {};
	protected int m_iProbe = -1;
	protected int m_iProbeKind;
	protected string m_sProbeA;
	protected string m_sProbeB;
	protected vector m_vProbeTarget;
	protected vector m_vProbeAngles;
	protected vector m_vProbeEyepiece;
	protected vector m_vProbeHand;
	protected vector m_vProbeHead;
	protected vector m_vProbeForward;
	//! Pairs that SetIKTarget accepted.
	protected ref array<string> m_aIkWorks = {};

	//------------------------------------------------------------------------------------------------
	protected vector BoneModel(string bone)
	{
		Animation anim = m_Character.GetAnimation();
		vector mat[4];
		if (!anim.GetBoneMatrix(anim.GetBoneIndex(bone), mat))
			return vector.Zero;

		return mat[3];
	}

	//------------------------------------------------------------------------------------------------
	protected void ProbeStart()
	{
		// Which IK bindings the player graph knows. SetIKTarget returns false for a binding it doesn't know.
		// Vanilla only ever uses "HeadLook" (SCR_AICinematicLookAt), so that one is the control.
		CharacterAnimationComponent anim = CharacterAnimationComponent.Cast(m_Character.FindComponent(CharacterAnimationComponent));
		array<string> bindings = {"HeadLook", "RightHandIK", "RightHand", "RightHand_IK_Target", "RightHandIKTarget", "RightArmIK", "RightArm", "HandIK", "HandsIK", "ArmIK", "WeaponIK", "WeaponAim", "Weapon", "SpineIK", "Spine_IK_Target", "LeftHandIK", "LeftHand_IK_Target"};
		array<string> bones = {"HeadLook", HAND_IK_BONE, "RightHand", "RightHandProp", "Spine_IK_Target", "LeftHand_IK_Target"};
		vector hand = BoneModel(HAND_IK_BONE);
		string accepted = "";
		foreach (string binding : bindings)
		{
			foreach (string bone : bones)
			{
				if (anim && anim.SetIKTarget(binding, bone, hand, vector.Zero))
				{
					m_aIkWorks.Insert(binding + "|" + bone);
					accepted += " " + binding + "/" + bone;
				}
			}
		}

		Info("SetIKTarget accepts (binding/bone):" + accepted);

		AddProbe(3, "", "");
		AddProbe(2, HAND_IK_BONE, "");
		AddProbe(2, "RightHandProp", "");
		AddProbe(2, "RightHand", "");
		AddProbe(2, "RightShoulder", "");
		AddProbe(2, "Spine5", "");
		int ikTests;
		foreach (string pair : m_aIkWorks)
		{
			array<string> parts = {};
			pair.Split("|", parts, false);
			if (parts[0] == "HeadLook" || ikTests >= 8)
				continue;

			AddProbe(1, parts[0], parts[1]);
			ikTests++;
		}

		// Last, so a target that sticks after the probe can't spoil the others
		AddProbe(1, "HeadLook", "HeadLook");
		m_iProbe = -1;
		ProbeNext();
	}

	//------------------------------------------------------------------------------------------------
	protected void AddProbe(int kind, string a, string b)
	{
		m_aProbeKinds.Insert(kind);
		m_aProbeA.Insert(a);
		m_aProbeB.Insert(b);
	}

	//------------------------------------------------------------------------------------------------
	protected void ProbeNext()
	{
		m_iProbe++;
		if (m_iProbe >= m_aProbeKinds.Count())
		{
			m_iProbeKind = 0;
			Info(string.Format("after the probes: gap %1 (compare with the calibration line below; a big change means a probe stuck)", Cm(WP_AimHold.MeasureGap(m_Character, m_Camera.GetOwner()))));
			CalibrateRest();
			return;
		}

		m_vProbeEyepiece = Eyepiece();
		m_vProbeHand = BoneModel("RightHand");
		m_vProbeHead = BoneModel("Head");
		m_vProbeForward = CameraForward();

		// IK targets: the hand IK target bone's own position, 5 cm higher, with its own rotation
		vector ik[4];
		Animation anim = m_Character.GetAnimation();
		anim.GetBoneMatrix(anim.GetBoneIndex(HAND_IK_BONE), ik);
		m_vProbeTarget = ik[3] + "0 0.05 0";
		vector rot[3];
		rot[0] = ik[0];
		rot[1] = ik[1];
		rot[2] = ik[2];
		m_vProbeAngles = Math3D.MatrixToAngles(rot) * Math.DEG2RAD;
		if (m_aProbeA[m_iProbe] == "HeadLook")
			m_vProbeTarget = BoneModel("Head") + "0 0.5 1";

		m_sProbeA = m_aProbeA[m_iProbe];
		m_sProbeB = m_aProbeB[m_iProbe];
		m_iProbeKind = m_aProbeKinds[m_iProbe];
		GetGame().GetCallqueue().CallLater(ProbeRead, PROBE_MS);
	}

	//------------------------------------------------------------------------------------------------
	protected vector CameraForward()
	{
		vector mat[4];
		m_Camera.GetOwner().GetWorldTransform(mat);
		return mat[2];
	}

	//------------------------------------------------------------------------------------------------
	//! From Tick, every frame while a probe runs.
	protected void ApplyMechanismProbe()
	{
		if (m_iProbeKind == 1)
		{
			CharacterAnimationComponent anim = CharacterAnimationComponent.Cast(m_Character.FindComponent(CharacterAnimationComponent));
			if (anim)
				anim.SetIKTarget(m_sProbeA, m_sProbeB, m_vProbeTarget, m_vProbeAngles);
		}
		else if (m_iProbeKind == 2)
		{
			Animation bones = m_Character.GetAnimation();
			bones.SetBone(m_Character, bones.GetBoneIndex(m_sProbeA), vector.Zero, "0 0.05 0", 1);
		}
		else if (m_iProbeKind == 3)
		{
			CharacterAnimationComponent animation = CharacterAnimationComponent.Cast(m_Character.FindComponent(CharacterAnimationComponent));
			if (animation)
				animation.SetAnimAimY(0);
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void ProbeRead()
	{
		vector eyepiece = m_Character.VectorToLocal(Eyepiece() - m_vProbeEyepiece);
		vector hand = BoneModel("RightHand") - m_vProbeHand;
		vector head = BoneModel("Head") - m_vProbeHead;
		float turn = Math.Acos(Math.Clamp(vector.Dot(CameraForward(), m_vProbeForward), -1, 1)) * Math.RAD2DEG;
		string what = "SetAnimAimY(0)";
		if (m_iProbeKind == 1)
			what = string.Format("SetIKTarget(%1, %2) 5 cm up", m_sProbeA, m_sProbeB);
		else if (m_iProbeKind == 2)
			what = string.Format("SetBone(%1) 5 cm up", m_sProbeA);

		Info(string.Format("probe %1: eyepiece moved %2 %3, right hand %4, head %5, camera turned %6 deg", what, Cm(eyepiece.Length()), eyepiece, hand, head, turn.ToString(-1, 1)));

		// Take it back off: a zero SetBone, and stop calling the rest
		if (m_iProbeKind == 2)
		{
			Animation bones = m_Character.GetAnimation();
			bones.SetBone(m_Character, bones.GetBoneIndex(m_sProbeA), vector.Zero, vector.Zero, 1);
		}

		m_iProbeKind = 0;
		GetGame().GetCallqueue().CallLater(ProbeNext, 800);
	}

	//------------------------------------------------------------------------------------------------
	// 1. Calibration
	//------------------------------------------------------------------------------------------------
	protected void CalibrateRest()
	{
		m_vRest = Eyepiece();
		m_Camera.GetOwner().GetWorldTransform(m_vRestCamera);
		m_vProbeBase = GetController().GetInputContext().GetWeaponIKTranslation();
		Info(string.Format("calibration at 30 up: gap %1 with no correction, engine weapon IK translation %2", Cm(WP_AimHold.MeasureGap(m_Character, m_Camera.GetOwner())), m_vProbeBase));
		m_aPushed.Clear();
		CalibratePush(0);
	}

	//------------------------------------------------------------------------------------------------
	protected void CalibratePush(int axis)
	{
		m_vProbe = vector.Zero;
		m_vProbe[axis] = PROBE;
		m_bProbing = true;
		GetGame().GetCallqueue().CallLater(CalibrateRead, 1200, false, axis);
	}

	//------------------------------------------------------------------------------------------------
	protected void CalibrateRead(int axis)
	{
		vector now = GetController().GetInputContext().GetWeaponIKTranslation();
		m_aPushed.Insert(Eyepiece());
		Info(string.Format("push %1 along axis %2: translation reads back %3", Cm(PROBE), axis, now));
		if (axis < 2)
		{
			CalibratePush(axis + 1);
			return;
		}

		m_bProbing = false;
		GetController().GetInputContext().SetWeaponIKTranslation(m_vProbeBase);
		CalibrateSolve();
	}

	//------------------------------------------------------------------------------------------------
	//! Response of the eyepiece to a unit push along each axis, in the camera's axes and the character's.
	protected void CalibrateSolve()
	{
		vector cameraAxes[3];
		cameraAxes[0] = m_vRestCamera[0];
		cameraAxes[1] = m_vRestCamera[1];
		cameraAxes[2] = m_vRestCamera[2];

		array<vector> inCamera = {};
		array<vector> inCharacter = {};
		float moved;
		for (int axis = 0; axis < 3; axis++)
		{
			vector shift = (m_aPushed[axis] - m_vRest) * (1 / PROBE);
			moved += shift.Length();
			inCamera.Insert(shift.InvMultiply3(cameraAxes));
			inCharacter.Insert(m_Character.VectorToLocal(shift));
			Info(string.Format("axis %1: eyepiece moved %2 per cm pushed; in camera axes %3, in character axes %4", axis, (shift.Length()).ToString(-1, 2), inCamera[axis], inCharacter[axis]));
		}

		if (!Check(moved > 0.6, string.Format("the weapon IK translation moves the camera (eyepiece moved %1 of 3 cm per cm pushed)", moved.ToString(-1, 2))))
		{
			Info("the engine ignores or overwrites the translation set from script: the correction can't work this way. Next options: set it from a thin modded command handler (HandleWeapons) or SCR_CharacterControllerComponent.OnApplyControls, or wait for Dan's aiming layer.");
			StartSweep();
			return;
		}

		float offCamera = OffDiagonal(inCamera);
		float offCharacter = OffDiagonal(inCharacter);
		WP_EAimHoldSpace space = WP_EAimHoldSpace.CAMERA;
		array<vector> response = inCamera;
		if (offCharacter < offCamera)
		{
			space = WP_EAimHoldSpace.CHARACTER;
			response = inCharacter;
		}

		// Enforce rejects a second "int axis" in the same method, hence a
		vector gain;
		for (int a = 0; a < 3; a++)
		{
			vector column = response[a];
			float own = column[a];
			if (Math.AbsFloat(own) > 0.2)
				gain[a] = 1 / own;
		}

		WP_Settings settings = WP_Settings.Get();
		settings.m_eAimHoldSpace = space;
		settings.m_vAimHoldAxisGain = gain;
		Info(string.Format("calibration: cross-talk %1 in camera axes, %2 in character axes. Using %3 with gains %4 for this run (defaults in WP_Settings: %5, %6)", offCamera.ToString(-1, 2), offCharacter.ToString(-1, 2), typename.EnumToString(WP_EAimHoldSpace, space), gain, typename.EnumToString(WP_EAimHoldSpace, m_eWasSpace), m_vWasGain));
		Check(space == m_eWasSpace && vector.Distance(gain, m_vWasGain) < 0.5, "WP_Settings default axes and gains match the calibration");
		Check(offCamera < 0.3 || offCharacter < 0.3, "the translation's axes line up with the camera's or the character's");
		StartSweep();
	}

	//------------------------------------------------------------------------------------------------
	//! How much of the response lands on the other axes (0 = each push moves the eyepiece along its own axis only).
	protected float OffDiagonal(array<vector> response)
	{
		float own;
		float other;
		for (int axis = 0; axis < 3; axis++)
		{
			vector column = response[axis];
			for (int i = 0; i < 3; i++)
			{
				if (i == axis)
					own += Math.AbsFloat(column[i]);
				else
					other += Math.AbsFloat(column[i]);
			}
		}

		if (own + other <= 0)
			return 1;

		return other / (own + other);
	}

	//------------------------------------------------------------------------------------------------
	// 2. Sweep
	//------------------------------------------------------------------------------------------------
	protected void StartSweep()
	{
		array<float> stand = {-60, -45, -30, -15, 0, 15, 30, 45, 60};
		foreach (float pitch : stand)
			AddSample(ECharacterStance.STAND, pitch);

		AddSample(ECharacterStance.CROUCH, -30);
		AddSample(ECharacterStance.CROUCH, 0);
		AddSample(ECharacterStance.CROUCH, 30);
		AddSample(ECharacterStance.PRONE, -15);
		AddSample(ECharacterStance.PRONE, 0);
		AddSample(ECharacterStance.PRONE, 15);
		m_iSample = 0;
		NextSample();
	}

	//------------------------------------------------------------------------------------------------
	protected void AddSample(ECharacterStance stance, float pitch)
	{
		m_aStances.Insert(stance);
		m_aPitches.Insert(pitch);
	}

	//------------------------------------------------------------------------------------------------
	protected void NextSample()
	{
		if (m_iSample >= m_aStances.Count())
		{
			// Back on his feet for the first-person part
			m_eStance = ECharacterStance.STAND;
			m_fPitch = 30;
			m_bSideView = false;
			GetGame().GetCameraManager().SetCamera(GetGame().GetPlayerController().GetPlayerCamera());
			WP_Settings.Get().m_bAimHoldEnabled = false;
			WaitReady("FirstPerson", 3000);
			return;
		}

		bool stanceChange = m_aStances[m_iSample] != m_eStance;
		m_eStance = m_aStances[m_iSample];
		m_fPitch = m_aPitches[m_iSample];
		WP_Settings.Get().m_bAimHoldEnabled = false;
		int settle = SETTLE_MS;
		if (stanceChange)
			settle = 3000;

		WaitReady("SampleOff", settle);
	}

	//------------------------------------------------------------------------------------------------
	protected string SampleName()
	{
		string stance = "stand";
		if (m_eStance == ECharacterStance.CROUCH)
			stance = "crouch";
		else if (m_eStance == ECharacterStance.PRONE)
			stance = "prone";

		return stance + "_" + m_fPitch.ToString();
	}

	//------------------------------------------------------------------------------------------------
	protected bool WantsScreenshot()
	{
		float pitch = Math.AbsFloat(m_fPitch);
		return (m_eStance == ECharacterStance.STAND && (pitch == 30 || pitch == 45)) || (m_eStance == ECharacterStance.CROUCH && pitch == 30) || (m_eStance == ECharacterStance.PRONE && pitch == 15);
	}

	//------------------------------------------------------------------------------------------------
	protected void SampleOff()
	{
		m_fGapOff = WP_AimHold.MeasureGap(m_Character, m_Camera.GetOwner());
		if (WantsScreenshot())
			System.MakeScreenshot("$profile:WarPhotographer/aimhold_" + SampleName() + "_off");

		WP_Settings.Get().m_bAimHoldEnabled = true;
		GetGame().GetCallqueue().CallLater(SampleOn, SETTLE_MS);
	}

	//------------------------------------------------------------------------------------------------
	protected void SampleOn()
	{
		CharacterControllerComponent controller = GetController();
		float gapOn = WP_AimHold.MeasureGap(m_Character, m_Camera.GetOwner());
		WP_AimHold hold = m_Camera.GetAimHold();
		if (WantsScreenshot())
			System.MakeScreenshot("$profile:WarPhotographer/aimhold_" + SampleName() + "_on");

		bool inStance = controller.GetStance() == m_eStance && controller.IsWeaponADS();
		string line = string.Format("%1 deg (%2): off %3, on %4, correction %5, engine translation under it %6, gave up %7, actual stance %8 raised %9",
			m_fPitch, SampleName(), Cm(m_fGapOff), Cm(gapOn), hold.GetOffset(), hold.GetEngineBase(), hold.HasGivenUp(), controller.GetStance(), controller.IsWeaponADS());

		if (!inStance)
		{
			Info("skipped, not in the stance with the camera up: " + line);
		}
		else if (Math.AbsFloat(m_fPitch) > 45)
		{
			// Past 45 degrees the arms may run out of reach: record, don't fail
			Info(line);
		}
		else
		{
			Check(gapOn >= 0 && gapOn < PASS_GAP && !hold.HasGivenUp(), "camera at the eye at " + line);
		}

		m_iSample++;
		NextSample();
	}

	//------------------------------------------------------------------------------------------------
	// 3. First person: how far the correction moves the player's own view
	//------------------------------------------------------------------------------------------------
	protected vector m_vViewOff;

	//------------------------------------------------------------------------------------------------
	protected vector ViewPosition()
	{
		vector mat[4];
		GetGame().GetCameraManager().CurrentCamera().GetWorldCameraTransform(mat);
		return mat[3];
	}

	//------------------------------------------------------------------------------------------------
	protected void FirstPersonOff(float pitch)
	{
		m_fPitch = pitch;
		m_vViewOff = ViewPosition();
		m_fGapOff = WP_AimHold.MeasureGap(m_Character, m_Camera.GetOwner());
		WP_Settings.Get().m_bAimHoldEnabled = true;
		GetGame().GetCallqueue().CallLater(FirstPersonOn, SETTLE_MS, false, pitch);
	}

	//------------------------------------------------------------------------------------------------
	protected void FirstPersonOn(float pitch)
	{
		vector view = ViewPosition();
		float gapOn = WP_AimHold.MeasureGap(m_Character, m_Camera.GetOwner());
		Info(string.Format("first person at %1 deg: the correction moves the view %2 (gap off %3, on %4). Check by hand that the view doesn't shake or jump when raising.", pitch, Cm(vector.Distance(view, m_vViewOff)), Cm(m_fGapOff), Cm(gapOn)));

		if (pitch > 0)
		{
			WP_Settings.Get().m_bAimHoldEnabled = false;
			m_fPitch = -30;
			GetGame().GetCallqueue().CallLater(FirstPersonOff, SETTLE_MS, false, -30.0);
			return;
		}

		Finish();
	}

	//------------------------------------------------------------------------------------------------
	protected void Finish()
	{
		GetGame().GetCallqueue().Remove(Tick);
		WP_Settings settings = WP_Settings.Get();
		settings.m_bAimHoldEnabled = m_bWasEnabled;
		// Keep the calibrated axes for the rest of this run; the log says what they were

		CharacterControllerComponent controller = GetController();
		if (controller)
		{
			controller.GetInputContext().SetAimingAngles(vector.Zero);
			controller.SetDisableViewControls(false);
			if (controller.GetStance() != ECharacterStance.STAND)
				controller.SetStanceChange(ECharacterStanceChange.STANCECHANGE_TOERECTED);

			controller.SetWeaponADS(true);
		}

		if (m_SideCamera)
			SCR_EntityHelper.DeleteEntityAndChildren(m_SideCamera);

		GetGame().GetCameraManager().SetCamera(GetGame().GetPlayerController().GetPlayerCamera());
		Print(string.Format("[WarPhotographer] SELFTEST aim hold done: %1 failures", m_iFailures), LogLevel.NORMAL);
		GetGame().GetCallqueue().CallLater(WP_SelfTest.AimHoldDone, 3000, false, m_iFailures);
	}
}
#endif
