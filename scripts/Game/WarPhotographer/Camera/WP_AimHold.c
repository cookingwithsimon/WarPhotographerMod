// War Photographer: keeps the raised camera at the photographer's eye when he looks up or down.
// Owned by: Camera.
//
// The camera borrows the pistol's animations. Its hold poses (WP_Camera_FaceADS_*, PR 16) put the eyepiece 3 cm in
// front of the right eye with a level view, but up/down aiming swings the arms about the shoulders, not about the eye,
// so the camera leaves the face: 11 cm at 30 degrees up and 13 cm at 30 down standing, 16 to 19 cm at 45 (PC run 1 of
// PR 43).
//
// Until the camera has an aiming layer of its own (Dan's animations, see docs/CAMERA.md "Looking up and down"), this
// puts it back by script. Every frame while raised it measures the eyepiece against the spot in front of the right eye
// bone, then bends both arms (upper arm, forearm, hand) with a two-bone solve so the wrists move by that gap while the
// hands keep their angle, so the camera keeps pointing where the player aims. The bends go on top of the animation
// with Animation.SetBoneMatrix, which takes an offset in the bone's own axes (PC run 2 of PR 43: SetBone moved
// RightShoulder along its own y axis; the weapon IK translation and SetIKTarget did nothing).
//
// It is a closed loop: each frame adds a share of the remaining gap to the bends it already holds, so it needs no table
// per pitch or stance, also takes out the sideways drift while the body catches up with a turn, and stops changing
// anything once the gap is inside the dead band (for example once an aiming layer keeps the camera at the eye).
//
// Runs on every machine that draws the character (the owner and proxies), from replicated aim and pose, so it sends
// nothing over the network. Not on a dedicated server: nothing there looks at the pose.

//! A bend held on one bone: an offset in the bone's own axes, applied with Animation.SetBoneMatrix. Rotation only.
class WP_AimHoldBone
{
	TNodeId m_iBone = -1;
	vector m_vX = "1 0 0";
	vector m_vY = "0 1 0";
	vector m_vZ = "0 0 1";
	bool m_bSet;

	//------------------------------------------------------------------------------------------------
	void Reset()
	{
		m_vX = "1 0 0";
		m_vY = "0 1 0";
		m_vZ = "0 0 1";
	}

	//------------------------------------------------------------------------------------------------
	//! Turn the bone (whose model axes are now 'now') so its model axes become the wanted ones, on top of the offset
	//! it already holds.
	void TurnTo(vector now[3], vector wantedX, vector wantedY)
	{
		// The change in the bone's own axes ...
		vector dx = wantedX.InvMultiply3(now);
		vector dy = wantedY.InvMultiply3(now);

		// ... after the offset it already holds
		vector held[3];
		held[0] = m_vX;
		held[1] = m_vY;
		held[2] = m_vZ;
		vector x = dx.Multiply3(held);
		vector y = dy.Multiply3(held);

		// Keep it a clean rotation as small errors pile up frame after frame
		x.Normalize();
		y = y - x * vector.Dot(x, y);
		y.Normalize();
		m_vX = x;
		m_vY = y;
		m_vZ = WP_AimHold.Cross(x, y);
	}

	//------------------------------------------------------------------------------------------------
	void Apply(IEntity character, Animation anim)
	{
		vector mat[4];
		mat[0] = m_vX;
		mat[1] = m_vY;
		mat[2] = m_vZ;
		mat[3] = vector.Zero;
		anim.SetBoneMatrix(character, m_iBone, mat);
		m_bSet = true;
	}

	//------------------------------------------------------------------------------------------------
	//! Back to the animation's own pose.
	void Clear(IEntity character, Animation anim)
	{
		Reset();
		if (m_bSet && character && anim)
			Apply(character, anim);

		m_bSet = false;
	}
}

class WP_AimHold
{
	//! Bone the eyepiece is held in front of (the hold poses use the same one).
	static const string EYE_BONE = "rightEye";
	protected static const float GIVE_UP_TIME = 0.75;

	//! Bends held: right upper arm, forearm, hand, then the same on the left.
	protected ref array<ref WP_AimHoldBone> m_aBones = {};
	protected IEntity m_BoneCharacter;
	protected bool m_bBonesFound;
	protected bool m_bActive;

	//! Seconds the gap has stayed over m_fAimHoldMaxOffset while correcting. If that goes on, the bends are making
	//! it worse: give up until the camera is lowered rather than twist the arms further.
	protected float m_fBadTime;
	protected bool m_bGaveUp;

	//! Last measurement: target minus eyepiece, in world space; and how far the right wrist was asked to move in
	//! total since the camera came up (for tests).
	protected vector m_vLastError;
	protected bool m_bHasMeasurement;
	protected vector m_vTotalMove;

	//------------------------------------------------------------------------------------------------
	void WP_AimHold()
	{
		for (int i = 0; i < 6; i++)
		{
			m_aBones.Insert(new WP_AimHoldBone());
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Upper arm, forearm and hand of the right side, then the left.
	static array<string> GetArmBoneNames()
	{
		array<string> names = {"RightArm", "RightForeArm", "RightHand", "LeftArm", "LeftForeArm", "LeftHand"};
		return names;
	}

	//------------------------------------------------------------------------------------------------
	static vector Cross(vector a, vector b)
	{
		return Vector(a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]);
	}

	//------------------------------------------------------------------------------------------------
	//! v turned by angle (radians) about the unit axis k.
	static vector Rotate(vector v, vector k, float angle)
	{
		if (angle == 0)
			return v;

		float c = Math.Cos(angle);
		float s = Math.Sin(angle);
		return v * c + Cross(k, v) * s + k * (vector.Dot(k, v) * (1 - c));
	}

	//------------------------------------------------------------------------------------------------
	//! The smallest turn that takes direction a to direction b: unit axis and angle (radians). Angle 0 if they line up.
	static void Between(vector a, vector b, out vector axis, out float angle)
	{
		vector c = Cross(a, b);
		float s = c.Length();
		axis = Vector(1, 0, 0);
		angle = 0;
		if (s < 0.000001)
			return;

		axis = c * (1 / s);
		angle = Math.Atan2(s, vector.Dot(a, b));
	}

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
		if (eyeBone == -1)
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
	//! Once a frame from WP_CameraComponent.EOnFrame, on every machine.
	void Update(IEntity camera, IEntity character, bool raised, float timeSlice)
	{
		m_bHasMeasurement = false;
		if (!raised)
			m_bGaveUp = false;

		if (!raised || m_bGaveUp || !IsWanted(character))
		{
			Release();
			return;
		}

		// The camera changed hands: take the bends off the old carrier first
		if (character != m_BoneCharacter)
		{
			Release();
			FindBones(character);
		}

		Animation anim = character.GetAnimation();
		vector eyepiece;
		vector target;
		if (!m_bBonesFound || !anim || !Measure(character, camera, eyepiece, target))
		{
			Release();
			return;
		}

		m_bHasMeasurement = true;
		m_vLastError = target - eyepiece;

		WP_Settings settings = WP_Settings.Get();
		float gap = m_vLastError.Length();
		if (gap > settings.m_fAimHoldMaxOffset)
			m_fBadTime += timeSlice;
		else
			m_fBadTime = 0;

		if (m_fBadTime > GIVE_UP_TIME)
		{
			WP_Log.Warning(string.Format("Camera at the eye: the eyepiece stayed %1 m from the eye while correcting, so the correction is off until the camera is lowered.", gap));
			m_bGaveUp = true;
			Release();
			return;
		}

		if (gap > settings.m_fAimHoldDeadBand)
		{
			// Close the gap over about m_fAimHoldResponse seconds
			float follow = 1;
			if (settings.m_fAimHoldResponse > 0)
				follow = Math.Clamp(timeSlice / settings.m_fAimHoldResponse, 0, 1);

			vector move = character.VectorToLocal(m_vLastError) * follow;
			if (BendArm(anim, 0, move))
				m_vTotalMove = m_vTotalMove + move;

			if (settings.m_bAimHoldLeftArm)
				BendArm(anim, 3, move);
		}

		// The bends are applied every frame, also when nothing changed, in case the engine clears them
		foreach (WP_AimHoldBone bone : m_aBones)
		{
			bone.Apply(character, anim);
		}

		m_bActive = true;
	}

	//------------------------------------------------------------------------------------------------
	protected void FindBones(IEntity character)
	{
		m_BoneCharacter = character;
		m_bBonesFound = false;
		if (!character || !character.GetAnimation())
			return;

		Animation anim = character.GetAnimation();
		array<string> names = GetArmBoneNames();
		for (int i = 0; i < 6; i++)
		{
			m_aBones[i].m_iBone = anim.GetBoneIndex(names[i]);
			m_aBones[i].Reset();
			m_aBones[i].m_bSet = false;
			if (m_aBones[i].m_iBone == -1)
				return;
		}

		m_bBonesFound = true;
	}

	//------------------------------------------------------------------------------------------------
	//! Move one wrist by 'move' (character space) with a two-bone solve that keeps the elbow on its side and the
	//! hand at its angle. first = index of the upper arm in m_aBones. False if the bones can't be read.
	protected bool BendArm(Animation anim, int first, vector move)
	{
		WP_AimHoldBone arm = m_aBones[first];
		WP_AimHoldBone fore = m_aBones[first + 1];
		WP_AimHoldBone hand = m_aBones[first + 2];
		vector armMat[4];
		vector foreMat[4];
		vector handMat[4];
		if (!anim.GetBoneMatrix(arm.m_iBone, armMat) || !anim.GetBoneMatrix(fore.m_iBone, foreMat) || !anim.GetBoneMatrix(hand.m_iBone, handMat))
			return false;

		vector shoulder = armMat[3];
		vector elbow = foreMat[3];
		vector wrist = handMat[3];
		float upper = vector.Distance(shoulder, elbow);
		float lower = vector.Distance(elbow, wrist);
		vector reach = wrist + move - shoulder;
		float distance = reach.Length();
		if (upper < 0.01 || lower < 0.01 || distance < 0.01)
			return false;

		vector along = reach * (1 / distance);
		distance = Math.Clamp(distance, Math.AbsFloat(upper - lower) + 0.005, upper + lower - 0.005);

		// Keep the elbow in the plane it bends in now, on the same side
		vector normal = Cross(elbow - shoulder, wrist - shoulder);
		if (normal.Length() < 0.000001)
			normal = Cross(elbow - shoulder, Vector(0, 1, 0));

		normal.Normalize();
		vector side = Cross(normal, along);
		side.Normalize();
		if (vector.Dot(side, elbow - shoulder) < 0)
			side = side * -1;

		float cosA = Math.Clamp((upper * upper + distance * distance - lower * lower) / (2 * upper * distance), -1, 1);
		float sinA = Math.Sqrt(1 - cosA * cosA);
		vector newElbow = shoulder + (along * cosA + side * sinA) * upper;
		vector newWrist = shoulder + along * distance;

		// Upper arm turns about the shoulder
		vector axis1;
		float angle1;
		Between(elbow - shoulder, newElbow - shoulder, axis1, angle1);

		// Forearm, after the upper arm's turn, turns about the elbow
		vector axis2;
		float angle2;
		Between(Rotate(wrist - elbow, axis1, angle1), newWrist - newElbow, axis2, angle2);

		vector now[3];
		now[0] = armMat[0];
		now[1] = armMat[1];
		now[2] = armMat[2];
		arm.TurnTo(now, Rotate(armMat[0], axis1, angle1), Rotate(armMat[1], axis1, angle1));

		// The forearm's axes once the upper arm has turned, and where they should end up
		for (int i = 0; i < 3; i++)
		{
			now[i] = Rotate(foreMat[i], axis1, angle1);
		}

		fore.TurnTo(now, Rotate(now[0], axis2, angle2), Rotate(now[1], axis2, angle2));

		// The hand keeps the angle it had, so the camera keeps pointing where the player aims
		for (int j = 0; j < 3; j++)
		{
			now[j] = Rotate(Rotate(handMat[j], axis1, angle1), axis2, angle2);
		}

		hand.TurnTo(now, handMat[0], handMat[1]);
		return true;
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
	//! Take the bends off (camera lowered, put away, or the correction turned off). The lowering animation hides the
	//! jump.
	void Release()
	{
		Animation anim;
		if (m_BoneCharacter)
			anim = m_BoneCharacter.GetAnimation();

		foreach (WP_AimHoldBone bone : m_aBones)
		{
			bone.Clear(m_BoneCharacter, anim);
		}

		m_bActive = false;
		m_fBadTime = 0;
		m_vTotalMove = vector.Zero;
	}

	//------------------------------------------------------------------------------------------------
	//! Target minus eyepiece at the last update, in world space. False if nothing was measured (not raised, no eye bone).
	bool GetLastError(out vector error)
	{
		error = m_vLastError;
		return m_bHasMeasurement;
	}

	//------------------------------------------------------------------------------------------------
	//! How far the right wrist has been asked to move since the camera came up, in character space.
	vector GetTotalMove()
	{
		return m_vTotalMove;
	}

	//------------------------------------------------------------------------------------------------
	//! The correction gave up and is off until the camera is lowered.
	bool HasGivenUp()
	{
		return m_bGaveUp;
	}
}
