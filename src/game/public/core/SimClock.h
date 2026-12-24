#pragma once

class SimClock
{
public:
	static constexpr double kStepSeconds = 1.0 / 60.0;
	static constexpr int kMaxStepsPerFrame = 4;
	static constexpr double kMaxFrameSeconds = kMaxStepsPerFrame * kStepSeconds;

	static float StepSeconds();

	int Advance(double frameSeconds);
	void Reset();
	double Alpha() const;

private:
	double accumulator_ = 0.0;
};
