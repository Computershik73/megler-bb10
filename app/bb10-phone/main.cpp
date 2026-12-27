/*
 * megler-phonewatch: the phone's text messages and calls for an Android app (megler_sms_received, megler_call_logged), as the W10M shell's player/PhoneEvents.cpp
 * has them from Windows. BlackBerry 10 gives them through Qt alone (bb::pim::message, bb::system::phone), which the player has no other use for: so this is a small
 * program of its own, started by the player of an app that may have them (app/bb10/phonewatch.c), with the app's own permissions -- its BAR asks the user for
 * access_sms_mms, access_phone and read_phonecall_details, where its manifest asks Android for the like (app/bb10-library/megler-lib.sh).
 *
 *   megler-phonewatch [sms] [calls]
 *
 * One line on stdout for each: "sms <ms since 1970> <from> <text>", "call <ms> <Android's type> <seconds> <number>", the fields apart by tabs, a tab, a line's end and a
 * backslash in them written \t, \n, \\. Only what comes while it runs: nothing of what the phone had before. "ready sms calls" once it listens. It ends with the
 * player: its stdout closed, or its parent another.
 */
#include "Watch.hpp"

#include <bb/pim/account/AccountService>
#include <bb/pim/account/Service>
#include <bb/pim/message/MessageBody>
#include <bb/pim/message/MessageContact>
#include <bb/pim/message/MimeTypes>

#include <QCoreApplication>
#include <QDateTime>
#include <QStringList>
#include <QTimer>

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

using namespace bb::pim::account;
using namespace bb::pim::message;
using namespace bb::system::phone;

static void say(const QStringList &fields)
{
    QStringList out;
    foreach (QString f, fields) out << f.replace('\\', "\\\\").replace('\t', "\\t").replace('\r', "").replace('\n', "\\n");
    const QByteArray line = out.join("\t").toUtf8() + "\n";
    if (fwrite(line.constData(), 1, (size_t)line.size(), stdout) != (size_t)line.size() || fflush(stdout) != 0) _exit(0);
}

Watch::Watch(bool messages, bool calls)
    : m_messages(0), m_phone(0), m_since(QDateTime::currentMSecsSinceEpoch()), m_parent(getppid())
{
    QStringList ready;
    ready << "ready";
    if (messages) {
        m_messages = new MessageService(this);
        if (connect(m_messages, SIGNAL(messageAdded(bb::pim::account::AccountKey, bb::pim::message::ConversationKey, bb::pim::message::MessageKey)), this,
                    SLOT(messageAdded(bb::pim::account::AccountKey, bb::pim::message::ConversationKey, bb::pim::message::MessageKey))))
            ready << "sms";
    }
    if (calls) {
        m_phone = new Phone(this);
        if (connect(m_phone, SIGNAL(callUpdated(const bb::system::phone::Call &)), this, SLOT(callUpdated(const bb::system::phone::Call &)))) ready << "calls";
    }
    QTimer *t = new QTimer(this);
    connect(t, SIGNAL(timeout()), this, SLOT(look()));
    t->start(5000);
    say(ready);
}

/* The player has ended without closing what it reads. */
void Watch::look()
{
    if (getppid() != m_parent) QCoreApplication::quit();
}

void Watch::messageAdded(AccountKey account, ConversationKey, MessageKey id)
{
    const Message m = m_messages->message(account, id);
    if (!m.isValid() || !m.isInbound() || m.mimeType() != MimeTypes::Sms) return;
    qint64 at = m.serverTimestamp().toMSecsSinceEpoch();
    const qint64 here = m.deviceTimestamp().toMSecsSinceEpoch();
    const QString key = QString("%1/%2").arg(account).arg(id);
    if (here && here + 60000 < m_since) return;      /* (one the phone puts in order anew, not one that has come) */
    if (m_told.contains(key)) return;
    m_told << key;
    if (at <= 0) at = here > 0 ? here : QDateTime::currentMSecsSinceEpoch();
    say(QStringList() << "sms" << QString::number(at) << m.sender().address() << m.body(MessageBody::PlainText).plainText());
}

/* A call as it goes on: told once it is over, as Android's log has it (1 incoming, 2 outgoing, 3 missed). */
void Watch::callUpdated(const Call &call)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const int id = call.callId();
    const CallState::Type state = call.callState();
    const CallType::Type type = call.callType();
    if (!m_calls.contains(id)) {
        OneCall c;
        if (state == CallState::Disconnected || state == CallState::Failed || state == CallState::Invalid) return;
        c.began = now;
        c.connected = 0;
        c.type = type == CallType::Incoming || state == CallState::Incoming ? 1 : 2;
        m_calls.insert(id, c);
    }
    OneCall &c = m_calls[id];
    if (!call.phoneNumber().isEmpty()) c.number = call.phoneNumber();
    if (state == CallState::Connected && !c.connected) c.connected = now;
    if (state != CallState::Disconnected && state != CallState::Failed) return;
    say(QStringList() << "call" << QString::number(c.began) << QString::number(c.type == 1 && (!c.connected || type == CallType::Missed) ? 3 : c.type)
                      << QString::number(c.connected ? (now - c.connected + 500) / 1000 : 0) << c.number);
    m_calls.remove(id);
}

int main(int argc, char **argv)
{
    signal(SIGPIPE, SIG_DFL);
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    if (!args.contains("sms") && !args.contains("calls")) {
        fprintf(stderr, "usage: megler-phonewatch [sms] [calls]\n");
        return 2;
    }
    qRegisterMetaType<bb::pim::account::AccountKey>("bb::pim::account::AccountKey");
    qRegisterMetaType<bb::pim::message::ConversationKey>("bb::pim::message::ConversationKey");
    qRegisterMetaType<bb::pim::message::MessageKey>("bb::pim::message::MessageKey");
    Watch watch(args.contains("sms"), args.contains("calls"));
    return app.exec();
}
