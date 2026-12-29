#include "resultscriptcheck.hpp"

#include <optional>

#include <apps/opencs/model/doc/messages.hpp>
#include <apps/opencs/model/prefs/category.hpp>
#include <apps/opencs/model/prefs/setting.hpp>
#include <apps/opencs/model/prefs/state.hpp>
#include <apps/opencs/model/world/data.hpp>
#include <apps/opencs/model/world/idcollection.hpp>
#include <apps/opencs/model/world/info.hpp>
#include <apps/opencs/model/world/infocollection.hpp>
#include <apps/opencs/model/world/record.hpp>
#include <apps/opencs/model/world/universalid.hpp>

#include <components/compiler/extensions0.hpp>
#include <components/esm3/loaddial.hpp>

namespace CSMTools
{
    std::vector<ScriptMessage> compileResultScript(const std::string& source, const ESM::RefId& actor,
        const CSMWorld::ScriptContext& context, Compiler::Locals& actorLocals, int warningsMode)
    {
        if (!actor.empty())
            if (std::optional<Compiler::Locals> locals = context.getObjectLocals(actor))
                return compileScript(source, context, warningsMode, &*locals);
        return compileScript(source, context, warningsMode, &actorLocals);
    }

    ResultScriptCheckStage::ResultScriptCheckStage(const CSMWorld::Data& data)
        : mData(data)
        , mContext(data)
    {
        Compiler::registerExtensions(mExtensions);
        mContext.setExtensions(&mExtensions);
        mContext.setDialogue(true);
    }

    int ResultScriptCheckStage::setup()
    {
        mWarningsMode = getWarningsMode(CSMPrefs::get()["Scripts"]["warnings"].toString());
        mIgnoreBaseRecords = CSMPrefs::get()["Reports"]["ignore-base-records"].isTrue();

        mContext.clear();
        mContext.setCheckIds(CSMPrefs::get()["Scripts"]["check-ids"].isTrue());
        mActorLocals = mContext.getActorLocals();

        return mData.getTopicInfos().getSize();
    }

    void ResultScriptCheckStage::perform(int stage, CSMDoc::Messages& messages)
    {
        const CSMWorld::Record<CSMWorld::Info>& record = mData.getTopicInfos().getRecord(stage);

        // Skip "Base" records (setting!) and "Deleted" records
        if ((mIgnoreBaseRecords && record.mState == CSMWorld::RecordBase::State_BaseOnly) || record.isDeleted())
            return;

        const CSMWorld::Info& info = record.get();
        if (info.mResultScript.empty())
            return;

        const int topic = mData.getTopics().searchId(info.mTopicId);
        if (topic == -1 || mData.getTopics().getRecord(topic).isDeleted())
            return;

        const CSMWorld::UniversalId id(CSMWorld::UniversalId::Type_TopicInfo, info.mId);
        for (const ScriptMessage& message :
            compileResultScript(info.mResultScript, info.mActor, mContext, mActorLocals, mWarningsMode))
            messages.add(id, "Result script: " + describe(message), "", message.mSeverity);
    }
}
