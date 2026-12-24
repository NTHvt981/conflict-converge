#include "core/SimClock.h"

float SimClock::StepSeconds()
{
	return static_cast<float>(kStepSeconds);
}

int SimClock::Advance(double frameSeconds)
{
	if (frameSeconds > kMaxFrameSeconds)
	{
		frameSeconds = kMaxFrameSeconds;
	}
	if (frameSeconds > 0.0)
	{
		accumulator_ += frameSeconds;
	}
	int steps = 0;
	while (steps < kMaxStepsPerFrame && accumulator_ >= kStepSeconds)
	{
		accumulator_ -= kStepSeconds;
		++steps;
	}
	return steps;
}

void SimClock::Reset()
{
	accumulator_ = 0.0;
}

double SimClock::Alpha() const
{
	return accumulator_ / kStepSeconds;
}
