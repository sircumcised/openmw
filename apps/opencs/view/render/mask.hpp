#ifndef CSV_RENDER_ELEMENTS_H
#define CSV_RENDER_ELEMENTS_H

namespace CSVRender
{

    /// Node masks used on the OSG scene graph in OpenMW-CS.
    /// @note See the respective file in OpenMW (apps/openmw/mwrender/vismask.hpp)
    /// for general usage hints about node masks.
    /// @copydoc MWRender::VisMask
    enum Mask : unsigned int
    {
        // elements that are part of the actual scene
        Mask_Hidden = 0x0,
        Mask_Reference = 0x1,
        Mask_Pathgrid = 0x2,
        Mask_Water = 0x4,
        Mask_Terrain = 0x8,

        // only visible in the "Game" lighting mode, see RenderWidget::setVisibilityMask
        Mask_Sky = 0x10,
        Mask_FarTerrain = 0x20,
        Mask_FarWater = 0x40,
        Mask_GameLighting = Mask_Sky | Mask_FarTerrain | Mask_FarWater,

        // used within models
        Mask_ParticleSystem = 0x100,

        Mask_Lighting = 0x200,

        // control elements
        Mask_CellMarker = 0x10000,
        Mask_CellArrow = 0x20000,
        Mask_CellBorder = 0x40000
    };

    /// The visibility in the "Game" lighting mode. Terrain and water of the distant cells follow those of the loaded
    /// ones, so the buttons hide both.
    constexpr unsigned int addGameLighting(unsigned int mask)
    {
        mask = (mask & ~Mask_GameLighting) | Mask_Sky;
        if ((mask & Mask_Terrain) != 0)
            mask |= Mask_FarTerrain;
        if ((mask & Mask_Water) != 0)
            mask |= Mask_FarWater;
        return mask;
    }
}

#endif
