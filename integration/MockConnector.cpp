#include "integration/MockConnector.h"

namespace SpiritPet {

MockConnector::MockConnector(QObject *parent)
    : QObject(parent)
{
}

void MockConnector::connect()
{
    if (m_state == ConnectorState::Connected)
        return;
    m_state = ConnectorState::Connected;
    emit stateChanged(m_state);
}

void MockConnector::disconnect()
{
    if (m_state == ConnectorState::Disconnected)
        return;
    m_state = ConnectorState::Disconnected;
    emit stateChanged(m_state);
}

} // namespace SpiritPet
