#pragma once

#include "ExpressionValue.h"
#include "Iterator.h"

class DebuggerWindow;
class Bytecode;
class UObject;
class UFunction;
class UState;
class Expression;
struct ExpressionEvalResult;

enum class FrameRunState
{
	Running,
	DebugBreak,
	StepInto,
	StepOver,
	StepOut
};

enum class LatentRunState
{
	Continue,
	Stop,
	Sleep,
	FinishAnim,
	FinishInterpolation,
	MoveTo,
	MoveToward,
	StrafeTo,
	StrafeFacing,
	TurnTo,
	TurnToward,
	WaitForLanding
};

struct Breakpoint
{
	NameString Class;
	NameString Function;
	NameString State;
	Expression* Expr = nullptr;
	UProperty* Property = nullptr; // For watchpoints. Not implemented yet.
	bool Enabled = true;
};

class Frame
{
public:
	static ExpressionValue Call(UFunction* func, UObject* instance, const ArrayView<ExpressionValue>& args);
	static std::string GetCallstack();
	static std::string GetDisassembly(Expression* statement);

	static bool AddBreakpoint(const NameString& cls, const NameString& func, const NameString& state = {}, int statementIndex = 0);

	static std::function<void()> RunDebugger;
	static Array<Breakpoint> Breakpoints;
	static Array<Frame*> Callstack;
	static FrameRunState RunState;
	static Frame* StepFrame;
	static Expression* StepExpression;
	static std::string ExceptionText;

	static void Break();
	static void Resume();
	static void StepInto();
	static void StepOver();
	static void StepOut();
	static void ThrowException(const std::string& text);

	static std::unique_ptr<Iterator> CreatedIterator;

	Frame(UObject* instance, UStruct* func, size_t statementIndex, bool isStateFrame);
	~Frame();

	void SetState(UStruct* func);
	void SetLatentState(LatentRunState state) { LatentState = state; }
	void SetHasCode(bool value) { HasCode = value; }
	void GotoLabel(const NameString& label);
	bool GotoSuperStateLabel(const NameString& label);
	void Tick();

	UStruct* GetFunc() const { return Func; }
	// The state a state frame is in. Func is the state whose code runs, which can be a state this one extends.
	UState* GetState() const { return State; }
	void SetStateNode(UState* state) { State = state; }
	void* GetVariables() const { return Variables; }
	std::string GetName();
	size_t GetStatementIndex() const { return StatementIndex; }
	// The statement the frame is on (the one before StatementIndex), or null when it has none: it hasn't started, or
	// it went to a state with no code there
	Expression* GetCurrentStatement() const;
	UObject* GetUObject() const { return Object; }
	LatentRunState GetLatentState() const { return LatentState; }

private:
	void InitVariables();
	void DeinitVariables();

	bool IsStateFrame = false;
	void* Variables = nullptr;
	UObject* Object = nullptr;
	UStruct* Func = nullptr;
	UState* State = nullptr;
	size_t StatementIndex = 0;
	LatentRunState LatentState = LatentRunState::Continue;
	Array<std::unique_ptr<Iterator>> Iterators;

	// UE1 clears a state frame's code pointer at "stop" and when GotoState finds no label, and a latent action that
	// finishes after that has no code to resume. Another object can start one on this frame: HP2's VendorManager calls
	// harry.TurnTo (latent) while harry sits in stateCutIdle, whose code is just "stop".
	bool HasCode = true;

	ExpressionEvalResult Run();
	void ProcessSwitch(const ExpressionValue& condition);

	static ExpressionEvalResult RunExpr(Expression* expr, UObject* self, UObject* context, void* variables);
	static ExpressionValue CallNative(UFunction* func, UObject* instance, const ArrayView<ExpressionValue>& args);
	static void TraceCall(UFunction* func, UObject* instance, const ArrayView<ExpressionValue>& args);

	struct ActiveCallStackFrame
	{
		ActiveCallStackFrame(Frame* frame) { Frame::Callstack.push_back(frame); }
		~ActiveCallStackFrame() { Frame::Callstack.pop_back(); }
	};

	Frame(const Frame&) = delete;
	Frame& operator=(const Frame&) = delete;
};
