#include <QDebug>
#include <QNetworkReply>
#include <QNetworkRequest>

#include "minecraft/auth/AccountData.h"
#include "minecraft/auth/AuthPolicy.h"
#include "minecraft/auth/steps/EntitlementsStep.h"
#include "minecraft/auth/steps/GetSkinStep.h"
#include "minecraft/auth/steps/LauncherLoginStep.h"
#include "minecraft/auth/steps/MSADeviceCodeStep.h"
#include "minecraft/auth/steps/MSAStep.h"
#include "minecraft/auth/steps/MinecraftProfileStep.h"
#include "minecraft/auth/steps/XboxAuthorizationStep.h"
#include "minecraft/auth/steps/XboxUserStep.h"
#include "tasks/Task.h"

#include "AuthFlow.h"

#include <Application.h>

AuthFlow::AuthFlow(AccountData* data, Action action, QObject* owner)
    : Task(),
      m_action(action),
      m_candidate(std::make_shared<AccountData>(owner && data && action == Action::Refresh ? *data : AccountData{})),
      m_owner(owner),
      m_data(data)
{
    if (!m_owner || !m_data) {
        return;
    }
    connect(owner, &QObject::destroyed, this, [this] {
        m_data = nullptr;
        if (Task::isRunning()) {
            abort();
        }
    });
    m_candidate->type = data->type;
    m_candidate->internalId = data->internalId;
    changeState(AccountTaskState::STATE_CREATED);
}

void AuthFlow::succeed()
{
    if (!m_owner || !m_data || m_aborted) {
        abort();
        return;
    }
    if (m_data->type == AccountType::MSA) {
        if (AuthPolicy::clientId(APPLICATION->getMSAClientID()) != m_clientId) {
            changeState(AccountTaskState::STATE_DISABLED, tr("The Microsoft client changed during sign-in. Start a new sign-in."));
            return;
        }
        if (m_action == Action::Refresh && !m_data->minecraftProfile.id.isEmpty() &&
            m_candidate->minecraftProfile.id.compare(m_data->minecraftProfile.id, Qt::CaseInsensitive) != 0) {
            changeState(AccountTaskState::STATE_DISABLED, tr("Microsoft returned a different Minecraft profile. Sign in again."));
            return;
        }
        *m_data = *m_candidate;
    }
    m_data->validity_ = Validity::Certain;
    changeState(AccountTaskState::STATE_SUCCEEDED, tr("Finished all authentication steps"));
}

void AuthFlow::executeTask()
{
    if (!m_owner || !m_data || m_aborted) {
        abort();
        return;
    }
    if (m_action != Action::Refresh && m_action != Action::DeviceCode) {
        changeState(AccountTaskState::STATE_DISABLED, tr("This sign-in method is no longer available. Use a Microsoft device code."));
        return;
    }
    if (m_data->type == AccountType::MSA) {
        m_clientId = AuthPolicy::clientId(APPLICATION->getMSAClientID());
        const auto gate = AuthPolicy::clientGate(m_clientId, m_candidate->msaClientID, m_action == Action::Refresh);
        if (gate != AuthPolicy::ClientGate::Ready) {
            changeState(AccountTaskState::STATE_DISABLED, gate == AuthPolicy::ClientGate::NotConfigured
                             ? AuthPolicy::notConfigured() : tr("The Microsoft client ID changed. Sign in again."));
            return;
        }
        m_candidate->networkError = QNetworkReply::NoError;
        m_candidate->errorString.clear();
        if (m_action == Action::DeviceCode) {
            auto deviceStep = makeShared<MSADeviceCodeStep>(m_candidate.get(), m_clientId);
            connect(deviceStep.get(), &MSADeviceCodeStep::authorizeWithBrowser, this, &AuthFlow::authorizeWithBrowserWithExtra);
            m_steps.append(deviceStep);
        } else {
            m_steps.append(makeShared<MSAStep>(m_candidate.get(), m_clientId));
        }
        m_steps.append(makeShared<XboxUserStep>(m_candidate.get()));
        m_steps.append(makeShared<XboxAuthorizationStep>(m_candidate.get(), &m_candidate->mojangservicesToken,
                                                          "rp://api.minecraftservices.com/", "Mojang"));
        m_steps.append(makeShared<LauncherLoginStep>(m_candidate.get()));
        m_steps.append(makeShared<EntitlementsStep>(m_candidate.get()));
        m_steps.append(makeShared<MinecraftProfileStep>(m_candidate.get()));
        m_steps.append(makeShared<GetSkinStep>(m_candidate.get()));
        for (const auto& step : m_steps) {
            step->retainAccountData(m_candidate);
        }
    }
    changeState(AccountTaskState::STATE_WORKING, tr("Initializing"));
    nextStep();
}

void AuthFlow::nextStep()
{
    if (m_aborted || !m_owner || !m_data || !Task::isRunning()) {
        return;
    }
    if (m_steps.size() == 0) {
        // we got to the end without an incident... assume this is all.
        m_currentStep.reset();
        succeed();
        return;
    }
    m_currentStep = m_steps.front();
    qDebug() << "AuthFlow:" << m_currentStep->describe();
    setStatus(m_currentStep->describe());
    if (m_aborted || !m_owner || !m_data) {
        return;
    }
    m_steps.pop_front();
    const auto current = m_currentStep;
    connect(current.get(), &AuthStep::finished, this, &AuthFlow::stepFinished);
    current->perform();
}

void AuthFlow::stepFinished(AccountTaskState resultingState, QString message)
{
    if (m_aborted || !m_owner || !m_data || !Task::isRunning() || sender() != m_currentStep.get()) {
        return;
    }
    if (changeState(resultingState, message))
        nextStep();
}

bool AuthFlow::changeState(AccountTaskState newState, QString reason)
{
    if (m_aborted || !m_owner || !m_data) {
        return false;
    }
    m_taskState = newState;
    QString status;
    // Finish writing the account before emitting any Qt status/UI signals,
    // because a listener can close the dialog and delete the owner.
    switch (newState) {
        case AccountTaskState::STATE_CREATED:
            status = tr("Waiting...");
            m_data->errorString.clear();
            break;
        case AccountTaskState::STATE_WORKING:
            if (!m_currentStep) {
                status = tr("Preparing to log in...");
            }
            m_data->accountState = AccountState::Working;
            break;
        case AccountTaskState::STATE_SUCCEEDED:
            status = tr("Authentication task succeeded.");
            m_data->accountState = AccountState::Online;
            break;
        case AccountTaskState::STATE_OFFLINE:
            status = tr("Failed to contact the authentication server.");
            m_data->networkError = m_candidate->networkError;
            m_data->errorString = reason;
            m_data->accountState = AccountState::Offline;
            break;
        case AccountTaskState::STATE_DISABLED:
            status = reason;
            m_data->errorString = reason;
            m_data->accountState = AccountState::Disabled;
            break;
        case AccountTaskState::STATE_FAILED_HARD:
            status = tr("Failed to authenticate. The session has expired.");
            m_data->errorString = reason;
            m_data->accountState = AccountState::Expired;
            break;
        case AccountTaskState::STATE_FAILED_GONE:
            status = tr("Failed to authenticate. The account no longer exists.");
            m_data->errorString = reason;
            m_data->accountState = AccountState::Gone;
            break;
        case AccountTaskState::STATE_FAILED_SOFT:
        default:
            status = tr("Encountered an error during authentication.");
            m_data->errorString = reason;
            m_data->accountState = AccountState::Errored;
            break;
    }
    setDetails(reason);
    if (!m_owner || m_aborted) {
        return false;
    }
    if (!status.isEmpty()) {
        setStatus(status);
    }
    if (!m_owner || m_aborted) {
        return false;
    }
    if (newState == AccountTaskState::STATE_CREATED || newState == AccountTaskState::STATE_WORKING) {
        return true;
    }
    if (newState == AccountTaskState::STATE_SUCCEEDED) {
        emitSucceeded();
    } else {
        emitFailed(reason);
    }
    return false;
}
bool AuthFlow::abort()
{
    if (m_aborted) {
        return true;
    }
    m_aborted = true;
    if (m_currentStep) {
        m_currentStep->abort();
    }
    emitAborted();
    return true;
}
