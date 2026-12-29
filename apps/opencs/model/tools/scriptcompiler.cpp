#include "scriptcompiler.hpp"

#include <algorithm>
#include <cctype>
#include <exception>
#include <iterator>
#include <set>
#include <sstream>
#include <utility>

#include <components/compiler/context.hpp>
#include <components/compiler/errorhandler.hpp>
#include <components/compiler/exception.hpp>
#include <components/compiler/extensions.hpp>
#include <components/compiler/fileparser.hpp>
#include <components/compiler/locals.hpp>
#include <components/compiler/scanner.hpp>
#include <components/compiler/scriptparser.hpp>
#include <components/compiler/tokenloc.hpp>
#include <components/misc/strings/lower.hpp>

namespace CSMTools
{
    namespace
    {
        constexpr int sMaxPasses = 10;

        class MessageCollector : public Compiler::ErrorHandler
        {
        public:
            std::vector<ScriptMessage> mMessages;

        private:
            static CSMDoc::Message::Severity getSeverity(Type type)
            {
                return type == WarningMessage ? CSMDoc::Message::Severity_Warning : CSMDoc::Message::Severity_Error;
            }

            void report(const std::string& message, const Compiler::TokenLoc& loc, Type type) override
            {
                ScriptMessage result{ message + " (" + loc.mLiteral + ")", getSeverity(type), loc.mLine, 0 };
                // The scanner has already counted the line break when it reports that something is missing before it.
                if (loc.mColumn == 0 && loc.mLine > 0)
                    --result.mLine;
                else
                {
                    // The scanner counts characters, and the literal is in UTF-8.
                    const auto length = std::count_if(loc.mLiteral.begin(), loc.mLiteral.end(),
                        [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; });
                    result.mColumn = std::max(0, loc.mColumn - static_cast<int>(length));
                }
                mMessages.push_back(std::move(result));
            }

            void report(const std::string& message, Type type) override
            {
                mMessages.push_back({ message, getSeverity(type) });
            }
        };

        /// \return Did the compiler stop at an error that it has reported?
        bool compile(const std::string& source, const Compiler::Context& context, Compiler::Locals* resultLocals,
            MessageCollector& messages)
        {
            try
            {
                std::istringstream input(source);
                Compiler::Scanner scanner(messages, input, context.getExtensions());
                if (resultLocals == nullptr)
                {
                    Compiler::FileParser parser(messages, context);
                    scanner.scan(parser);
                }
                else
                {
                    Compiler::ScriptParser parser(messages, context, *resultLocals);
                    scanner.scan(parser);
                }
            }
            catch (const Compiler::SourceException&)
            {
                return true;
            }
            catch (const std::exception& error)
            {
                messages.mMessages.push_back({ error.what(), CSMDoc::Message::Severity_SeriousError });
            }
            return false;
        }

        /// Takes a wrong line out of a script.
        /// \return false if the lines after it would lose their meaning
        bool removeLine(std::string& line, const Compiler::Extensions* extensions)
        {
            const std::size_t begin = line.find_first_not_of(" \t\r:");
            if (begin == std::string::npos)
                return false;

            std::string word;
            std::size_t end;
            const bool quoted = line[begin] == '"';
            if (quoted)
            {
                end = line.find('"', begin + 1);
                if (end == std::string::npos)
                    return false;
                ++end;
            }
            else
            {
                end = begin;
                while (end < line.size() && (std::isalnum(static_cast<unsigned char>(line[end])) || line[end] == '_'))
                    ++end;
                word = Misc::StringUtils::lowerCase(std::string_view(line).substr(begin, end - begin));
            }

            // Keep the block, because its end follows.
            if (word == "if" || word == "elseif" || word == "while")
            {
                line = word + " ( 0 )";
                return true;
            }

            const std::size_t next = line.find_first_not_of(" \t", end);
            const bool reference = next != std::string::npos && line.compare(next, 2, "->") == 0;
            const bool command = !quoted
                && (word == "set" || word == "messagebox"
                    || (extensions != nullptr && extensions->searchKeyword(word) != 0));
            if (!reference && !command)
                return false;

            line.clear();
            return true;
        }

        std::vector<std::string> splitLines(const std::string& source)
        {
            std::vector<std::string> result;
            std::istringstream stream(source);
            for (std::string line; std::getline(stream, line);)
                result.push_back(std::move(line));
            return result;
        }

        /// After a MessageBox the scanner lets text in quotes continue on the next line.
        /// \return Is there such text at the start or the end of a line? Without that line the rest would lose its
        /// meaning, because the closing quote would open new text.
        bool touchesOpenString(const std::vector<std::string>& lines, int line)
        {
            bool open = false;
            bool multiline = false;
            for (int i = 0; i <= line; ++i)
            {
                if (i == line && open)
                    return true;
                multiline = multiline || Misc::StringUtils::lowerCase(lines[i]).find("messagebox") != std::string::npos;
                for (const char c : lines[i])
                {
                    if (c == '"')
                        open = !open;
                    else if (c == ';' && !open)
                        break;
                }
                open = open && multiline;
            }
            return open;
        }

        std::string joinLines(const std::vector<std::string>& lines)
        {
            std::string result;
            for (const std::string& line : lines)
            {
                result += line;
                result += '\n';
            }
            return result;
        }
    }

    std::string describe(const ScriptMessage& message)
    {
        if (message.mLine < 0)
            return message.mText;
        return message.mText + " @ line " + std::to_string(message.mLine + 1) + ", column "
            + std::to_string(message.mColumn + 1);
    }

    int getWarningsMode(std::string_view value)
    {
        if (value == "Ignore")
            return 0;
        if (value == "Strict")
            return 2;
        return 1;
    }

    std::vector<ScriptMessage> compileScript(const std::string& source, const Compiler::Context& context,
        int warningsMode, Compiler::Locals* resultLocals)
    {
        std::vector<ScriptMessage> result;
        std::vector<std::string> lines = splitLines(source);
        std::set<int> removed;
        // The game adds a line break to the result of a dialogue.
        std::string text = resultLocals == nullptr ? source : source + "\n";

        for (int pass = 1;; ++pass)
        {
            MessageCollector collector;
            collector.setWarningsMode(warningsMode);
            const bool stopped = compile(text, context, resultLocals, collector);
            std::vector<ScriptMessage>& messages = collector.mMessages;

            // The parser goes on after a declaration in a result, so it also misses the end of the text.
            if (resultLocals != nullptr && stopped && messages.size() > 1 && messages.back().mLine < 0
                && !context.canDeclareLocals())
                messages.pop_back();

            // The last message is the one that stopped the compiler.
            const int line = stopped && !messages.empty() ? messages.back().mLine : -1;
            if (pass == sMaxPasses || line < 0 || line >= static_cast<int>(lines.size())
                || !removed.insert(line).second || touchesOpenString(lines, line)
                || !removeLine(lines[line], context.getExtensions()))
            {
                std::move(messages.begin(), messages.end(), std::back_inserter(result));
                break;
            }

            // The next pass reports the other lines again.
            std::copy_if(messages.begin(), messages.end(), std::back_inserter(result),
                [&](const ScriptMessage& message) { return message.mLine == line; });
            text = joinLines(lines);
        }

        std::stable_sort(result.begin(), result.end(), [](const ScriptMessage& left, const ScriptMessage& right) {
            return static_cast<unsigned>(left.mLine) < static_cast<unsigned>(right.mLine); // -1 comes last
        });
        return result;
    }
}
