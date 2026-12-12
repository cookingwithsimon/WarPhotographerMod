// War Photographer: makes a captured photo look like it was shot on film, a few rows per Step().
// Owned by: Capture.
//
// Runs between the shrink (WP_ImageScaleJob) and the DDS writer, so the look is baked into the stored image and every
// screen and upload shows it. It is the film stock only: exposure, depth of field and ISO grain are already in the
// screenshot (WP_PhotoLook).
//   - a tone curve per colour layer: soft toe, rolled-off highlights, a warm stock
//   - slightly less saturation, as dyes give
//   - halation: a faint red-orange glow round blown highlights, light bouncing back off the film base
//   - grain, strongest in the midtones, and a little light fall-off towards the corners
// Integer maths per pixel, to keep it cheap. Settings, curves included: the "Film look" block in WP_Settings.

class WP_FilmLookJob
{
	protected static const int NOISE_SIZE = 128;
	protected static const int CELL = 8;			//!< halation is worked out at 1/8 size
	protected static const int HALATION_FROM = 205;	//!< the darkest channel above this counts as a blown highlight
	protected static const int HALATION_MAX = 50;

	protected static const int BLUR_PASSES = 4;		//!< halation blur: across, down, across, down
	protected static ref array<int> s_aNoise;		//!< NOISE_SIZE x NOISE_SIZE grain, standard deviation 64
	protected static ref array<float> s_aNoiseRaw;	//!< while s_aNoise is being built

	protected ref WP_Image m_Image;
	protected int m_iNextRow;

	protected ref array<int> m_aCurveR = {};
	protected ref array<int> m_aCurveG = {};
	protected ref array<int> m_aCurveB = {};
	protected ref array<int> m_aGrain = {};			//!< grain strength by brightness, in 1/16 levels
	protected ref array<int> m_aFallOff = {};		//!< per column, in 1/256
	protected ref array<int> m_aGlow = {};			//!< halation map, in 1/16 levels
	protected ref array<int> m_aGlowRow = {};
	protected int m_iCellsX;
	protected int m_iCellsY;
	protected ref array<int> m_aBlurred = {};		//!< the blur pass being built
	protected int m_iGlowRow;						//!< next row of cells to sample or blur
	protected int m_iBlurPass;						//!< 0 while sampling, then 1..BLUR_PASSES
	protected bool m_bPrepared;
	protected bool m_bAnyGlow;
	protected int m_iNoiseX;
	protected int m_iNoiseY;
	protected int m_iSaturation;					//!< in 1/256
	protected int m_iHalation;						//!< in 1/256
	protected float m_fFallOff;

	//------------------------------------------------------------------------------------------------
	void WP_FilmLookJob(notnull WP_Image image)
	{
		m_Image = image;

		WP_Settings settings = WP_Settings.Get();
		m_iSaturation = Math.Round(settings.m_fFilmSaturation * 256);
		m_iHalation = Math.Round(settings.m_fFilmHalation * 256);
		m_fFallOff = settings.m_fFilmFallOff;

		BuildCurve(settings.m_aFilmCurveRed, m_aCurveR);
		BuildCurve(settings.m_aFilmCurveGreen, m_aCurveG);
		BuildCurve(settings.m_aFilmCurveBlue, m_aCurveB);

		for (int level = 0; level < 256; level++)
		{
			float away = level - 110;
			float mid = Math.Clamp(1 - Math.AbsFloat(away) / 145, 0, 1);
			int strength = Math.Round(settings.m_fFilmGrain * (0.45 + 0.55 * mid) * 16);
			m_aGrain.Insert(strength);
		}

		float halfWidth = image.m_iWidth * 0.5;
		for (int x = 0; x < image.m_iWidth; x++)
		{
			float across = (x - halfWidth) / halfWidth;
			int loss = Math.Round(across * across * m_fFallOff * 128);
			m_aFallOff.Insert(loss);
		}

		// A different piece of grain for every frame
		m_iNoiseX = Math.RandomInt(0, NOISE_SIZE);
		m_iNoiseY = Math.RandomInt(0, NOISE_SIZE);
	}

	//------------------------------------------------------------------------------------------------
	//! knots: output level at input 0, 32, 64 ... 256. A list that isn't 9 long gives a straight line (no change).
	protected void BuildCurve(array<int> knots, notnull array<int> curve)
	{
		if (!knots || knots.Count() != 9)
		{
			WP_Log.Warning("Film look: a tone curve needs 9 values; using a straight one");
			knots = {0, 32, 64, 96, 128, 160, 192, 224, 255};
		}

		for (int level = 0; level < 256; level++)
		{
			int knot = level / 32;
			int part = level - knot * 32;
			curve.Insert((knots[knot] * (32 - part) + knots[knot + 1] * part + 16) / 32);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Work for up to budgetMs. Returns true once the whole image is done. The grain table (once per session) and the
	//! halation map are built a row at a time too, so no step runs much past its budget.
	bool Step(int budgetMs)
	{
		int started = System.GetTickCount();
		while (!s_aNoise || s_aNoise.Count() < NOISE_SIZE * NOISE_SIZE)
		{
			BuildNoiseRow();
			if (System.GetTickCount() - started >= budgetMs)
				return false;
		}

		while (!m_bPrepared)
		{
			m_bPrepared = BuildGlowRow();
			if (System.GetTickCount() - started >= budgetMs)
				return false;
		}

		while (m_iNextRow < m_Image.m_iHeight)
		{
			DevelopRow(m_iNextRow);
			m_iNextRow++;
			if (System.GetTickCount() - started >= budgetMs)
				break;
		}

		return m_iNextRow >= m_Image.m_iHeight;
	}

	//------------------------------------------------------------------------------------------------
	//! Made once and kept: near-normal noise, smeared a little so a grain is wider than one pixel. One row per call:
	//! first the raw rows, then the smeared ones (which need the raw row above, wrapping round).
	protected static void BuildNoiseRow()
	{
		if (!s_aNoiseRaw)
			s_aNoiseRaw = {};
		if (!s_aNoise)
			s_aNoise = {};

		if (s_aNoiseRaw.Count() < NOISE_SIZE * NOISE_SIZE)
		{
			for (int i = 0; i < NOISE_SIZE; i++)
			{
				s_aNoiseRaw.Insert(Math.RandomFloat(-1, 1) + Math.RandomFloat(-1, 1) + Math.RandomFloat(-1, 1));
			}
			return;
		}

		int y = s_aNoise.Count() / NOISE_SIZE;
		int row = y * NOISE_SIZE;
		int rowAbove = ((y + NOISE_SIZE - 1) & (NOISE_SIZE - 1)) * NOISE_SIZE;
		for (int x = 0; x < NOISE_SIZE; x++)
		{
			int left = (x + NOISE_SIZE - 1) & (NOISE_SIZE - 1);
			float grain = s_aNoiseRaw[row + x] + 0.5 * s_aNoiseRaw[row + left] + 0.5 * s_aNoiseRaw[rowAbove + x];
			// The three uniforms have deviation 1, the smear makes it 1.22
			int stored = Math.Round(grain * 52.3);
			s_aNoise.Insert(stored);
		}

		if (s_aNoise.Count() >= NOISE_SIZE * NOISE_SIZE)
			s_aNoiseRaw = null;
	}

	//------------------------------------------------------------------------------------------------
	//! The halation map, one row of cells (or one row of one blur pass) per call. True once it is ready.
	protected bool BuildGlowRow()
	{
		if (m_iGlowRow == 0 && m_iBlurPass == 0)
		{
			m_iCellsX = m_Image.m_iWidth / CELL;
			m_iCellsY = m_Image.m_iHeight / CELL;
			if (m_iHalation <= 0 || m_iCellsX < 2 || m_iCellsY < 2)
				return true;
		}

		if (m_iBlurPass == 0)
		{
			SampleGlowRow(m_iGlowRow);
			m_iGlowRow++;
			if (m_iGlowRow < m_iCellsY)
				return false;

			if (!m_bAnyGlow)
				return true;

			m_iGlowRow = 0;
			m_iBlurPass = 1;
			return false;
		}

		// Two passes each way: odd passes across, even passes down
		if (m_iBlurPass - (m_iBlurPass / 2) * 2 == 1)
			BlurGlowRow(m_iGlowRow, 1, 0);
		else
			BlurGlowRow(m_iGlowRow, 0, 1);

		m_iGlowRow++;
		if (m_iGlowRow < m_iCellsY)
			return false;

		m_aGlow = m_aBlurred;
		m_aBlurred = {};
		m_iGlowRow = 0;
		m_iBlurPass++;
		return m_iBlurPass > BLUR_PASSES;
	}

	//------------------------------------------------------------------------------------------------
	//! Glow for one row of 8x8 cells: how far the darkest channel of four sample pixels is above HALATION_FROM.
	protected void SampleGlowRow(int cy)
	{
		for (int cx = 0; cx < m_iCellsX; cx++)
		{
			// Four pixels stand for the 8x8 cell
			int sum = 0;
			for (int s = 0; s < 4; s++)
			{
				int px = cx * CELL + 2 + (s & 1) * 4;
				int py = cy * CELL + 2 + (s >> 1) * 4;
				int c = m_Image.m_aPixels[py * m_Image.m_iWidth + px];
				int low = (c >> 16) & 255;
				int g = (c >> 8) & 255;
				int b = c & 255;
				if (g < low)
					low = g;
				if (b < low)
					low = b;

				low = low - HALATION_FROM;
				if (low > HALATION_MAX)
					low = HALATION_MAX;
				if (low > 0)
					sum += low;
			}

			if (sum > 0)
				m_bAnyGlow = true;

			m_aGlow.Insert(sum * 4);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Five-cell average along one axis, for one row of cells, into m_aBlurred.
	protected void BlurGlowRow(int cy, int stepX, int stepY)
	{
		for (int cx = 0; cx < m_iCellsX; cx++)
		{
			int sum = 0;
			for (int k = -2; k <= 2; k++)
			{
				int sx = Math.ClampInt(cx + k * stepX, 0, m_iCellsX - 1);
				int sy = Math.ClampInt(cy + k * stepY, 0, m_iCellsY - 1);
				sum += m_aGlow[sy * m_iCellsX + sx];
			}

			m_aBlurred.Insert(sum / 5);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! The glow for pixel row y at each cell centre, blended between the two nearest cell rows.
	protected bool LoadGlowRow(int y)
	{
		m_aGlowRow.Clear();
		int at = Math.ClampInt(y - CELL / 2, 0, (m_iCellsY - 1) * CELL - 1);
		int upper = at / CELL;
		int part = at - upper * CELL;
		bool any = false;
		for (int cx = 0; cx < m_iCellsX; cx++)
		{
			int value = (m_aGlow[upper * m_iCellsX + cx] * (CELL - part) + m_aGlow[(upper + 1) * m_iCellsX + cx] * part) / CELL;
			if (value > 0)
				any = true;

			m_aGlowRow.Insert(value);
		}

		return any;
	}

	//------------------------------------------------------------------------------------------------
	protected void DevelopRow(int y)
	{
		int width = m_Image.m_iWidth;
		int rowBase = y * width;
		int noiseRow = ((y + m_iNoiseY) & (NOISE_SIZE - 1)) * NOISE_SIZE;

		float halfHeight = m_Image.m_iHeight * 0.5;
		float down = (y - halfHeight) / halfHeight;
		int rowLight = 256 - Math.Round(down * down * m_fFallOff * 128);

		bool glowing = m_bAnyGlow && LoadGlowRow(y);
		int lastGlow = (m_iCellsX - 1) * CELL - 1;

		for (int x = 0; x < width; x++)
		{
			int c = m_Image.m_aPixels[rowBase + x];
			int r = (c >> 16) & 255;
			int g = (c >> 8) & 255;
			int b = c & 255;
			int luma = (77 * r + 150 * g + 29 * b) >> 8;

			r = luma + ((r - luma) * m_iSaturation) / 256;
			g = luma + ((g - luma) * m_iSaturation) / 256;
			b = luma + ((b - luma) * m_iSaturation) / 256;

			if (glowing)
			{
				int at = x - CELL / 2;
				if (at < 0)
					at = 0;
				if (at > lastGlow)
					at = lastGlow;

				int cell = at >> 3;
				int part = at & 7;
				int glow = ((m_aGlowRow[cell] * (8 - part) + m_aGlowRow[cell + 1] * part) * m_iHalation) >> 11;
				// Still in 1/16 levels here
				r += glow >> 4;
				g += (glow * 11) >> 9;
				b += glow >> 8;
			}

			int light = rowLight - m_aFallOff[x];
			r = (r * light) / 256;
			g = (g * light) / 256;
			b = (b * light) / 256;

			if (r < 0)
				r = 0;
			if (r > 255)
				r = 255;
			if (g < 0)
				g = 0;
			if (g > 255)
				g = 255;
			if (b < 0)
				b = 0;
			if (b > 255)
				b = 255;

			int grain = (s_aNoise[noiseRow + ((x + m_iNoiseX) & (NOISE_SIZE - 1))] * m_aGrain[luma]) / 1024;
			r = m_aCurveR[r] + grain;
			g = m_aCurveG[g] + grain;
			b = m_aCurveB[b] + grain;

			if (r < 0)
				r = 0;
			if (r > 255)
				r = 255;
			if (g < 0)
				g = 0;
			if (g > 255)
				g = 255;
			if (b < 0)
				b = 0;
			if (b > 255)
				b = 255;

			m_Image.m_aPixels[rowBase + x] = (r << 16) | (g << 8) | b;
		}
	}
}
