#ifndef MEGLER_PHONE_WATCH_HPP
#define MEGLER_PHONE_WATCH_HPP

#include <bb/pim/account/Account>
#include <bb/pim/message/Message>
#include <bb/pim/message/MessageService>
#include <bb/system/phone/Call>
#include <bb/system/phone/Phone>

#include <QMap>
#include <QObject>
#include <QSet>

/* See main.cpp. */
class Watch : public QObject
{
    Q_OBJECT
public:
    Watch(bool messages, bool calls);

private slots:
    void messageAdded(bb::pim::account::AccountKey account, bb::pim::message::ConversationKey conversation, bb::pim::message::MessageKey message);
    void callUpdated(const bb::system::phone::Call &call);
    void look();

private:
    struct OneCall {
        qint64 began, connected;
        int type;
        QString number;
    };
    bb::pim::message::MessageService *m_messages;
    bb::system::phone::Phone *m_phone;
    qint64 m_since;
    int m_parent;
    QSet<QString> m_told;
    QMap<int, OneCall> m_calls;
};

#endif
