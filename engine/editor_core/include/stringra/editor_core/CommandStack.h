#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace stringra::editor {

struct EditorContext;

// 单条可撤销编辑（文档 02 §10.2）。
class ICommand {
public:
    virtual ~ICommand() = default;

    virtual std::string_view GetName() const = 0;
    virtual void Execute(EditorContext& ctx) = 0;
    virtual void Undo(EditorContext& ctx) = 0;

    // 返回 true 表示 next 已被本命令合并（本命令的 after 状态更新为 next 的 after）。
    virtual bool TryMerge(const ICommand& next) { (void)next; return false; }
    virtual bool IsMergeable() const { return false; }
};

// 命令栈：撤销/重做、事务、合并、200 条上限（AC-12）。
class CommandStack {
public:
    static constexpr std::size_t kMaxDepth = 200;

    CommandStack() = default;
    ~CommandStack() = default;

    CommandStack(const CommandStack&) = delete;
    CommandStack& operator=(const CommandStack&) = delete;

    // 执行并入栈。若处于事务中，命令归入当前事务。
    void Execute(EditorContext& ctx, std::unique_ptr<ICommand> command);

    // 命令的效果已由调用方直接应用（例如 Inspector/Gizmo 先改数据），仅入栈。
    // 撤销/重做语义与 Execute 相同。
    void PushExecuted(EditorContext& ctx, std::unique_ptr<ICommand> command);

    bool Undo(EditorContext& ctx);
    bool Redo(EditorContext& ctx);

    void BeginTransaction(EditorContext& ctx, std::string_view name);
    void EndTransaction(EditorContext& ctx);
    void CancelTransaction(EditorContext& ctx);
    [[nodiscard]] bool IsInTransaction() const { return inTransaction_; }
    [[nodiscard]] std::string_view TransactionName() const { return transactionName_; }

    void Clear();

    [[nodiscard]] bool CanUndo() const { return !undoStack_.empty(); }
    [[nodiscard]] bool CanRedo() const { return !redoStack_.empty(); }
    [[nodiscard]] std::string_view GetUndoName() const;
    [[nodiscard]] std::string_view GetRedoName() const;
    [[nodiscard]] std::size_t Count() const { return undoStack_.size(); }
    [[nodiscard]] std::size_t RedoCount() const { return redoStack_.size(); }

private:
    void PushCommand(EditorContext& ctx, std::unique_ptr<ICommand> command);
    void TrimToLimit();

    std::vector<std::unique_ptr<ICommand>> undoStack_;
    std::vector<std::unique_ptr<ICommand>> redoStack_;

    std::vector<std::unique_ptr<ICommand>> transactionChildren_;
    std::string transactionName_;
    bool        inTransaction_ = false;
};

} // namespace stringra::editor
