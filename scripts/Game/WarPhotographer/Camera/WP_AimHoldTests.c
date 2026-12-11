// War Photographer: in-game check that the raised camera stays at the eye when the photographer looks up or down
// (WP_AimHold). Diag builds only, with -wpSelfTestAimHold; WP_SelfTest starts it once the camera is raised and gets
// control back through WP_SelfTest.AimHoldDone.
// Owned by: Camera.
//
// 1. Sweep: standing from 60 down to 60 up, crouched and prone, each with the correction off and then on. Prints the
//    gap between the eyepiece and its spot 3 cm in front of the right eye, how far each hand moved against the camera
//    (the grip should hold), and how far the camera turned (it should keep pointing where the player aims). Side-on
//    screenshots of the steep ones: aimhold_<stance>_<pitch>_<off|on>.bmp in $profile:WarPhotographer.
// 2. Standing at 30 up once more with only the right arm bent (m_bAimHoldLeftArm off), to see whether the game moves
//    the left hand with the camera by itself.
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
	//! The right hand may move this much against the camera (it holds it), the left hand this much (it supports the
	//! lens), and the camera may turn this many degrees, between off and on.
	protected static const float PASS_RIGHT_HAND = 0.01;
	protected static const float PASS_LEFT_HAND = 0.03;
	protected static const float PASS_TURN = 3;
	protected static const int SETTLE_MS = 1500;

	protected IEntity m_Character;
	protected WP_CameraComponent m_Camera;
	protected CameraBase m_SideCamera;
	protected int m_iFailures;

	//! What the per-frame tick holds the character at.
	protected ECharacterStance m_eStance = ECharacterStance.STAND;
	protected float m_fPitch;
	protected bool m_bSideView = true;

	//! Sweep plan: stance, pitch and left arm per sample; the index of the one running.
	protected ref array<int> m_aStances = {};
	protected ref array<float> m_aPitches = {};
	protected ref array<bool> m_aLeftArm = {};
	protected int m_iSample;
	protected int m_iWaits;

	//! Correction off: the gap, both hands in the camera's space, the camera's direction.
	protected float m_fGapOff;
	protected vector m_vRightOff;
	protected vector m_vLeftOff;
	protected vector m_vForwardOff;

	//! Settings the run changes, to put back.
	protected bool m_bWasEnabled;
	protected bool m_bWasLeftArm;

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
		m_bWasLeftArm = settings.m_bAimHoldLeftArm;

		vector eyepiece;
		vector target;
		Check(WP_AimHold.Measure(m_Character, m_Camera.GetOwner(), eyepiece, target), "the character has the " + WP_AimHold.EYE_BONE + " bone");
		array<string> arms = WP_AimHold.GetArmBoneNames();
		Animation anim = m_Character.GetAnimation();
		bool armsFound = true;
		foreach (string bone : arms)
		{
			if (anim.GetBoneIndex(bone) == -1)
				armsFound = false;
		}

		Check(armsFound, "the character has the arm bones the correction bends");

		m_SideCamera = CameraBase.Cast(GetGame().SpawnEntity(CameraBase, GetGame().GetWorld()));
		if (m_SideCamera)
		{
			m_SideCamera.SetVerticalFOV(40);
			GetGame().GetCameraManager().SetCamera(m_SideCamera);
		}

		GetGame().GetCallqueue().CallLater(Tick, 0, true);

		array<float> stand = {-60, -45, -30, -15, 0, 15, 30, 45, 60};
		foreach (float pitch : stand)
		{
			AddSample(ECharacterStance.STAND, pitch, true);
		}

		AddSample(ECharacterStance.STAND, 30, false);
		AddSample(ECharacterStance.CROUCH, -30, true);
		AddSample(ECharacterStance.CROUCH, 0, true);
		AddSample(ECharacterStance.CROUCH, 30, true);
		AddSample(ECharacterStance.PRONE, -15, true);
		AddSample(ECharacterStance.PRONE, 0, true);
		AddSample(ECharacterStance.PRONE, 15, true);
		m_iSample = 0;
		m_iWaits = 0;
		NextSample();
	}

	//------------------------------------------------------------------------------------------------
	protected void AddSample(ECharacterStance stance, float pitch, bool leftArm)
	{
		m_aStances.Insert(stance);
		m_aPitches.Insert(pitch);
		m_aLeftArm.Insert(leftArm);
	}

	//------------------------------------------------------------------------------------------------
	//! Every frame: hold the stance, the camera up, the view pitch and the side camera.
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

		PlaceSideCamera();
	}

	//------------------------------------------------------------------------------------------------
	//! Side on from the right, level with the head, so up and down show as the camera leaving the face.
	protected void PlaceSideCamera()
	{
		if (!m_SideCamera || !m_bSideView)
			return;

		vector head = BoneWorld("Head");
		vector body[4];
		m_Character.GetWorldTransform(body);
		vector from = head + body[0] * 1.4 + body[2] * 0.3 + "0 0.05 0";
		vector look[4];
		Math3D.DirectionAndUpMatrix((head - from).Normalized(), "0 1 0", look);
		look[3] = from;
		m_SideCamera.SetWorldTransform(look);
	}

	//------------------------------------------------------------------------------------------------
	protected vector BoneWorld(string bone)
	{
		Animation anim = m_Character.GetAnimation();
		vector mat[4];
		if (!anim.GetBoneMatrix(anim.GetBoneIndex(bone), mat))
			return vector.Zero;

		return m_Character.CoordToParent(mat[3]);
	}

	//------------------------------------------------------------------------------------------------
	protected vector CameraForward()
	{
		vector mat[4];
		m_Camera.GetOwner().GetWorldTransform(mat);
		return mat[2];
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
		if (next == "SampleOff")
			SampleOff();
		else if (next == "FirstPerson")
			FirstPersonOff(30);
	}

	//------------------------------------------------------------------------------------------------
	// 1 and 2. Sweep
	//------------------------------------------------------------------------------------------------
	protected void NextSample()
	{
		WP_Settings settings = WP_Settings.Get();
		if (m_iSample >= m_aStances.Count())
		{
			// Back on his feet for the first-person part
			settings.m_bAimHoldLeftArm = m_bWasLeftArm;
			m_eStance = ECharacterStance.STAND;
			m_fPitch = 30;
			m_bSideView = false;
			GetGame().GetCameraManager().SetCamera(GetGame().GetPlayerController().GetPlayerCamera());
			settings.m_bAimHoldEnabled = false;
			WaitReady("FirstPerson", 3000);
			return;
		}

		bool stanceChange = m_aStances[m_iSample] != m_eStance;
		m_eStance = m_aStances[m_iSample];
		m_fPitch = m_aPitches[m_iSample];
		settings.m_bAimHoldLeftArm = m_aLeftArm[m_iSample];
		settings.m_bAimHoldEnabled = false;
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

		string name = stance + "_" + m_fPitch.ToString();
		if (!WP_Settings.Get().m_bAimHoldLeftArm)
			name += "_rightarmonly";

		return name;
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
		IEntity camera = m_Camera.GetOwner();
		m_fGapOff = WP_AimHold.MeasureGap(m_Character, camera);
		m_vRightOff = camera.CoordToLocal(BoneWorld("RightHand"));
		m_vLeftOff = camera.CoordToLocal(BoneWorld("LeftHand"));
		m_vForwardOff = CameraForward();
		if (WantsScreenshot())
			System.MakeScreenshot("$profile:WarPhotographer/aimhold_" + SampleName() + "_off");

		WP_Settings.Get().m_bAimHoldEnabled = true;
		GetGame().GetCallqueue().CallLater(SampleOn, SETTLE_MS);
	}

	//------------------------------------------------------------------------------------------------
	protected void SampleOn()
	{
		CharacterControllerComponent controller = GetController();
		IEntity camera = m_Camera.GetOwner();
		WP_AimHold hold = m_Camera.GetAimHold();
		float gapOn = WP_AimHold.MeasureGap(m_Character, camera);
		float rightShift = vector.Distance(camera.CoordToLocal(BoneWorld("RightHand")), m_vRightOff);
		float leftShift = vector.Distance(camera.CoordToLocal(BoneWorld("LeftHand")), m_vLeftOff);
		float turn = Math.Acos(Math.Clamp(vector.Dot(CameraForward(), m_vForwardOff), -1, 1)) * Math.RAD2DEG;
		if (WantsScreenshot())
			System.MakeScreenshot("$profile:WarPhotographer/aimhold_" + SampleName() + "_on");

		bool inStance = controller.GetStance() == m_eStance && controller.IsWeaponADS();
		string line = string.Format("%1: gap off %2, on %3; against the camera the right hand moved %4, the left %5; camera turned %6 deg; wrist moved %7, gave up %8",
			SampleName(), Cm(m_fGapOff), Cm(gapOn), Cm(rightShift), Cm(leftShift), turn.ToString(-1, 1), hold.GetTotalMove(), hold.HasGivenUp());

		if (!inStance)
		{
			Info(string.Format("skipped, not in the stance with the camera up (stance %1, raised %2): %3", controller.GetStance(), controller.IsWeaponADS(), line));
		}
		else if (!WP_Settings.Get().m_bAimHoldLeftArm)
		{
			// Only the right arm bent: if the left hand still kept up with the camera, the game moves it itself
			Info(line + string.Format(" (left hand %1 the camera by itself)", LeftFollows(leftShift)));
		}
		else if (Math.AbsFloat(m_fPitch) > 45)
		{
			// Past 45 degrees the arms may run out of reach: record, don't fail
			Info(line);
		}
		else
		{
			Check(gapOn >= 0 && gapOn < PASS_GAP && !hold.HasGivenUp(), "camera at the eye at " + line);
			Check(rightShift < PASS_RIGHT_HAND && leftShift < PASS_LEFT_HAND && turn < PASS_TURN, "grip holds and the camera keeps its aim at " + SampleName());
		}

		m_iSample++;
		NextSample();
	}

	//------------------------------------------------------------------------------------------------
	protected string LeftFollows(float leftShift)
	{
		if (leftShift < PASS_LEFT_HAND)
			return "follows";

		return "does not follow";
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
		settings.m_bAimHoldLeftArm = m_bWasLeftArm;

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
