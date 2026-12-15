#pragma once

#include <QImage>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSet>

#include "minecraft/auth/AccountData.h"
#include "minecraft/auth/AuthStep.h"
#include "tasks/Task.h"

class AuthFlow : public Task {
    Q_OBJECT

   public:
    enum class Action { Refresh = 0, DeviceCode = 2 };  // 1 was browser sign-in; never reuse it.

    explicit AuthFlow(AccountData* data, Action action, QObject* owner);
    virtual ~AuthFlow() = default;

    void executeTask() override;

    AccountTaskState taskState() { return m_taskState; }

   public slots:
    bool abort() override;

   signals:
    void authorizeWithBrowserWithExtra(QString url, QString code, int expiresIn);

   protected:
    void succeed();
    void nextStep();

   private slots:
    // NOTE: true -> non-terminal state, false -> terminal state
    bool changeState(AccountTaskState newState, QString reason = QString());
    void stepFinished(AccountTaskState resultingState, QString message);

   private:
    AccountTaskState m_taskState = AccountTaskState::STATE_CREATED;
    Action m_action;
    QString m_clientId;
    std::shared_ptr<AccountData> m_candidate;
    bool m_aborted = false;
    QList<AuthStep::Ptr> m_steps;
    AuthStep::Ptr m_currentStep;
    QPointer<QObject> m_owner;
    AccountData* m_data = nullptr;
};
