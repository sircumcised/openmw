#ifndef CSM_TOOLS_SCRIPTCOMPILER_H
#define CSM_TOOLS_SCRIPTCOMPILER_H

#include <string>
#include <string_view>
#include <vector>

#include <apps/opencs/model/doc/messages.hpp>

namespace Compiler
{
    class Context;
    class Locals;
}

namespace CSMTools
{
    struct ScriptMessage
    {
        std::string mText;
        CSMDoc::Message::Severity mSeverity;
        int mLine = -1; // starts at 0, -1 if the message has no place in the text
        int mColumn = 0; // first character of the token, starts at 0
    };

    /// \return Text of a message with its line and column
    std::string describe(const ScriptMessage& message);

    /// \param value Value of the setting Scripts/warnings
    /// \return Mode for Compiler::ErrorHandler
    int getWarningsMode(std::string_view value);

    /// Compiles a script and returns the problems in the order of the lines. The compiler stops at most errors.
    /// Where the rest still makes sense, this function takes the wrong line out and compiles again.
    /// \param resultLocals nullptr for a script. Otherwise the text is the result of a dialogue, and these are the
    /// local variables of the actor.
    std::vector<ScriptMessage> compileScript(const std::string& source, const Compiler::Context& context,
        int warningsMode, Compiler::Locals* resultLocals = nullptr);
}

#endif
