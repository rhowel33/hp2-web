
#include "Precomp.h"
#include "VisibleParticles.h"
#include "VisibleFrame.h"
#include "RenderSubsystem.h"
#include "RenderDevice/RenderDevice.h"
#include "Packages/Engine/Actors/UParticleFX.h"
#include "Packages/Engine/Resources/UPalette.h"
#include "Packages/Engine/Resources/Textures/UTexture.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Engine.h"

void VisibleParticles::Draw(VisibleFrame* frame, UParticleFX* actor)
{
	if (actor->Particles.empty())
		return;

	int style = actor->Style();
	float drawScale = actor->DrawScale();
	vec3 viewSide = frame->ViewRotation.YAxis;
	vec3 viewUp = frame->ViewRotation.ZAxis;
	vec3 viewForward = frame->ViewRotation.XAxis;

	for (const UParticleFX::Particle& p : actor->Particles)
	{
		UTexture* texture = p.Texture ? p.Texture->GetAnimTexture() : nullptr;
		if (!texture || p.CurWidth <= 0.0f || p.CurLength <= 0.0f)
			continue;
		if (style == STY_Translucent && p.Alpha <= 0.0f)
			continue;

		engine->render->UpdateTexture(texture);

		TextureInfo texinfo;
		texinfo.Texture = texture;
		texinfo.CacheID = (uint64_t)(ptrdiff_t)texture;
		texinfo.bRealtimeChanged = texture->TextureModified;
		if (texture->TextureModified)
			texture->TextureModified = false;
		texinfo.Format = texture->UsedFormat;
		texinfo.Mips = texture->UsedMipmaps.data();
		texinfo.NumMips = (int)texture->UsedMipmaps.size();
		texinfo.USize = texture->USize();
		texinfo.VSize = texture->VSize();
		if (texture->Palette())
			texinfo.Palette = (TextureColor*)texture->Palette()->Colors.data();

		float texwidth = (float)texture->UsedMipmaps.front().Width;
		float texheight = (float)texture->UsedMipmaps.front().Height;

		uint32_t renderflags = PF_TwoSided;
		vec3 light = p.Color;
		if (style == STY_Translucent)
		{
			renderflags |= PF_Translucent;
			light *= p.Alpha; // Additive, so fading is darkening
		}
		else if (style == STY_Modulated)
		{
			renderflags |= PF_Modulated;
			light = vec3(1.0f);
		}
		else if (style == STY_Masked)
		{
			renderflags |= PF_Masked;
		}
		if (texture->bMasked())
			renderflags |= PF_Masked;
		if (actor->bNoSmooth())
			renderflags |= PF_NoSmooth;
		renderflags |= texture->PolyFlags();
		if (renderflags & PF_Invisible)
			continue;

		vec3 center = actor->GetParticleWorldPosition(p);
		float halfWidth = p.CurWidth * 0.5f * drawScale;
		float halfLength = p.CurLength * 0.5f * drawScale;

		vec3 corners[4];
		switch (actor->RenderPrimitive())
		{
		case UParticleFX::PPRIM_Line:
		case UParticleFX::PPRIM_Liquid:
		case UParticleFX::PPRIM_TriTube:
		{
			// Stretched along the direction of travel, turned to face the camera
			vec3 axis = dot(p.Velocity, p.Velocity) > 0.0001f ? normalize(p.Velocity) : viewUp;
			vec3 side = cross(axis, viewForward);
			side = dot(side, side) > 0.0001f ? normalize(side) * halfWidth : viewSide * halfWidth;
			vec3 head = center;
			vec3 tail = center - axis * (halfLength * 2.0f);
			corners[0] = tail - side;
			corners[1] = tail + side;
			corners[2] = head + side;
			corners[3] = head - side;
			break;
		}
		case UParticleFX::PPRIM_Shard:
		{
			// A flat piece in its own plane, spinning
			vec3 a = cross(p.ShardAxis, vec3(0.0f, 0.0f, 1.0f));
			if (dot(a, a) < 0.0001f)
				a = vec3(1.0f, 0.0f, 0.0f);
			a = normalize(a);
			vec3 b = normalize(cross(p.ShardAxis, a));
			vec3 side = (a * std::cos(p.Spin) + b * std::sin(p.Spin)) * halfWidth;
			vec3 up = (b * std::cos(p.Spin) - a * std::sin(p.Spin)) * halfLength;
			corners[0] = center - side - up;
			corners[1] = center + side - up;
			corners[2] = center + side + up;
			corners[3] = center - side + up;
			break;
		}
		default: // PPRIM_Billboard
		{
			float c = std::cos(p.Spin), s = std::sin(p.Spin);
			vec3 side = (viewSide * c + viewUp * s) * halfWidth;
			vec3 up = (viewUp * c - viewSide * s) * halfLength;
			corners[0] = center - side - up;
			corners[1] = center + side - up;
			corners[2] = center + side + up;
			corners[3] = center - side + up;
			break;
		}
		}

		GouraudVertex vertices[4];
		const vec2 uvs[4] = { { 0.0f, texheight }, { texwidth, texheight }, { texwidth, 0.0f }, { 0.0f, 0.0f } };
		for (int i = 0; i < 4; i++)
		{
			vertices[i].Point = corners[i];
			vertices[i].UV = uvs[i];
			vertices[i].Light = light;
			vertices[i].Fog = vec4(0.0f);
		}
		frame->Device->DrawGouraudPolygon(&frame->Frame, texinfo, vertices, 4, renderflags);
	}

	engine->render->Stats.Actors++;
}
