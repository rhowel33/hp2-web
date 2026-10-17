#pragma once

class VisibleFrame;
class UParticleFX;

// Draws an HP2 ParticleFX system (DrawType DT_Particles)
class VisibleParticles
{
public:
	void Draw(VisibleFrame* frame, UParticleFX* actor);
};
