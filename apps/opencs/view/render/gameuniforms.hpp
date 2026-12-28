#ifndef OPENCS_VIEW_GAMEUNIFORMS_H
#define OPENCS_VIEW_GAMEUNIFORMS_H

#include <osg/StateSet>
#include <osg/Uniform>

#include <components/sceneutil/statesetupdater.hpp>

namespace CSVRender
{
    /// Cull callback for the root of a scene: the uniforms that the game sets at the root of its scene and that are not
    /// zero. The NIF loader only sets them on materials with another value, so without this the shaders of all other
    /// objects read 0 and draw neither glow nor specular light.
    ///
    /// The state set of the root is no place for them. Its update callbacks swap two copies of that state set, so a
    /// later change would only be seen in every second frame.
    class GameUniforms final : public SceneUtil::StateSetUpdater
    {
    public:
        void setDefaults(osg::StateSet* stateSet) override
        {
            stateSet->addUniform(new osg::Uniform("emissiveMult", 1.f));
            stateSet->addUniform(new osg::Uniform("specStrength", 1.f));
        }
    };
}

#endif
