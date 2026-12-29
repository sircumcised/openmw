#ifndef COMPILER_CONTEXT_H_INCLUDED
#define COMPILER_CONTEXT_H_INCLUDED

#include <string>
namespace ESM
{
    class RefId;
}

namespace Compiler
{
    class ErrorHandler;
    class Extensions;
    struct TokenLoc;

    class Context
    {
        const Extensions* mExtensions;

    public:
        Context()
            : mExtensions(nullptr)
        {
        }

        virtual ~Context() = default;

        virtual bool canDeclareLocals() const = 0;
        ///< Is the compiler allowed to declare local variables?

        void setExtensions(const Extensions* extensions = nullptr) { mExtensions = extensions; }

        const Extensions* getExtensions() const { return mExtensions; }

        virtual char getGlobalType(const std::string& name) const = 0;
        ///< 'l: long, 's': short, 'f': float, ' ': does not exist.

        virtual std::pair<char, bool> getMemberType(const std::string& name, const ESM::RefId& id) const = 0;
        ///< Return type of member variable \a name in script \a id or in script of reference of
        /// \a id
        /// \return first: 'l: long, 's': short, 'f': float, ' ': does not exist.
        /// second: true: script of reference

        virtual bool isId(const ESM::RefId& name) const = 0;
        ///< Does \a name match an ID, that can be referenced?

        /// Called for every text argument of a command, to report values that do not exist. Does nothing by default.
        /// \param command Keyword code of the instruction or function
        /// \param index Position of the argument, starting at 0
        virtual void checkArgument(
            int command, int index, const std::string& value, const TokenLoc& loc, ErrorHandler& errorHandler) const
        {
        }

        /// Called for every explicit reference ("id"->command). Does nothing by default.
        virtual void checkReference(const std::string& id, const TokenLoc& loc, ErrorHandler& errorHandler) const {}
    };
}

#endif
