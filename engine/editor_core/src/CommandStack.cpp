#include "stringra/editor_core/CommandStack.h"

#include "stringra/editor_core/EditorContext.h"

namespace stringra::editor {

namespace {

// 事务结束时的组合命令：子命令已按顺序执行过；重做时再按顺序执行，撤销时反序撤销。
class CompositeCommand final : public ICommand {
public:
    explicit CompositeCommand(std::string name) : name_(std::move(name)) {}

    void Add(std::unique_ptr<ICommand> command) {
        if (command) children_.push_back(std::move(command));
    }

    [[nodiscard]] bool Empty() const { return children_.empty(); }

    std::string_view GetName() const override { return name_; }

    void Execute(EditorContext& ctx) override {
        for (auto& child : children_) child->Execute(ctx);
    }

    void Undo(EditorContext& ctx) override {
        for (auto it = children_.rbegin(); it != children_.rend(); ++it) {
            (*it)->Undo(ctx);
        }
    }

private:
    std::string name_;
    std::vector<std::unique_ptr<ICommand>> children_;
};

} // namespace

void CommandStack::Execute(EditorContext& ctx,
                           std::unique_ptr<ICommand> command) {
    if (!command) return;
    command->Execute(ctx);
    PushCommand(ctx, std::move(command));
}

void CommandStack::PushExecuted(EditorContext& ctx,
                                std::unique_ptr<ICommand> command) {
    if (!command) return;
    PushCommand(ctx, std::move(command));
}

void CommandStack::PushCommand(EditorContext& ctx,
                               std::unique_ptr<ICommand> command) {
    if (inTransaction_) {
        transactionChildren_.push_back(std::move(command));
        ctx.sceneDirty = true;
        return;
    }

    // 合并：仅在栈顶与本次命令都可合并，且命令自身判定可合并时进行。
    if (!undoStack_.empty() && undoStack_.back()->IsMergeable() &&
        command->IsMergeable() && undoStack_.back()->TryMerge(*command)) {
        redoStack_.clear();
        ctx.sceneDirty = true;
        return;
    }

    undoStack_.push_back(std::move(command));
    redoStack_.clear();
    TrimToLimit();
    ctx.sceneDirty = true;
}

bool CommandStack::Undo(EditorContext& ctx) {
    if (inTransaction_ || undoStack_.empty()) return false;

    std::unique_ptr<ICommand> command = std::move(undoStack_.back());
    undoStack_.pop_back();
    command->Undo(ctx);
    redoStack_.push_back(std::move(command));
    ctx.sceneDirty = true;
    return true;
}

bool CommandStack::Redo(EditorContext& ctx) {
    if (inTransaction_ || redoStack_.empty()) return false;

    std::unique_ptr<ICommand> command = std::move(redoStack_.back());
    redoStack_.pop_back();
    command->Execute(ctx);
    undoStack_.push_back(std::move(command));
    TrimToLimit();
    ctx.sceneDirty = true;
    return true;
}

void CommandStack::BeginTransaction(EditorContext& ctx, std::string_view name) {
    (void)ctx;
    if (inTransaction_) EndTransaction(ctx);
    inTransaction_ = true;
    transactionName_ = std::string(name);
    transactionChildren_.clear();
}

void CommandStack::EndTransaction(EditorContext& ctx) {
    if (!inTransaction_) return;
    inTransaction_ = false;

    if (!transactionChildren_.empty()) {
        auto composite = std::make_unique<CompositeCommand>(transactionName_);
        for (auto& child : transactionChildren_) composite->Add(std::move(child));
        transactionChildren_.clear();

        undoStack_.push_back(std::move(composite));
        redoStack_.clear();
        TrimToLimit();
        ctx.sceneDirty = true;
    }
    transactionName_.clear();
}

void CommandStack::CancelTransaction(EditorContext& ctx) {
    if (!inTransaction_) return;
    inTransaction_ = false;

    for (auto it = transactionChildren_.rbegin(); it != transactionChildren_.rend(); ++it) {
        (*it)->Undo(ctx);
    }
    transactionChildren_.clear();
    transactionName_.clear();
}

void CommandStack::Clear() {
    undoStack_.clear();
    redoStack_.clear();
    transactionChildren_.clear();
    transactionName_.clear();
    inTransaction_ = false;
}

std::string_view CommandStack::GetUndoName() const {
    return undoStack_.empty() ? std::string_view{} : undoStack_.back()->GetName();
}

std::string_view CommandStack::GetRedoName() const {
    return redoStack_.empty() ? std::string_view{} : redoStack_.back()->GetName();
}

void CommandStack::TrimToLimit() {
    while (undoStack_.size() > kMaxDepth) {
        undoStack_.erase(undoStack_.begin());
    }
}

} // namespace stringra::editor
