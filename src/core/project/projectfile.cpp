// SPDX-FileCopyrightText: 2026 OpenUaSim contributors
// SPDX-License-Identifier: MIT

///
/// \file projectfile.cpp
/// \brief Implements reading and writing of OpenUaSim project files.
///

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QMetaEnum>
#include <QSysInfo>

#include <tuple>

#include "alarmrules.h"
#include "methodstatuses.h"
#include "projectfile.h"
#include "simulation/signalgenerator.h"
#include "simulation/valuecast.h"

namespace {

const QStringList kAccessLevels = { QStringLiteral("Read"), QStringLiteral("Write"),
                                    QStringLiteral("Read/Write") };

///
/// \brief Recovers access levels written as translated UI labels by earlier versions.
/// \param access Stored access level.
/// \return Stable access level, or the original text when it is not a legacy label.
///
QString canonicalAccess(const QString &access)
{
    static const QStringList legacy = {QStringLiteral("Чтение"), QStringLiteral("Запись"),
                                       QStringLiteral("Чтение/запись")};
    const int index = legacy.indexOf(access);
    return index < 0 ? access : kAccessLevels.at(index);
}

///
/// \brief Translates a message of the project file reader.
/// \param text Source text.
/// \return Translated text.
///
QString tr(const char *text)
{
    return QCoreApplication::translate("ProjectFile", text);
}

///
/// \brief Returns the stored name of a node kind.
/// \param kind Node kind.
/// \return "folder", "object", "variable" or "method".
///
QString kindKey(NodeDefinition::Kind kind)
{
    switch (kind) {
    case NodeDefinition::Kind::Folder:   return QStringLiteral("folder");
    case NodeDefinition::Kind::Object:   return QStringLiteral("object");
    case NodeDefinition::Kind::Variable: return QStringLiteral("variable");
    case NodeDefinition::Kind::Method:   return QStringLiteral("method");
    }
    return {};
}

///
/// \brief Returns the stored name of a method action.
/// \param action Action to name.
/// \return "reset" or "setValue".
///
QString methodKey(NodeDefinition::MethodAction action)
{
    switch (action) {
    case NodeDefinition::MethodAction::Reset:    return QStringLiteral("reset");
    case NodeDefinition::MethodAction::SetValue: return QStringLiteral("setValue");
    case NodeDefinition::MethodAction::Scenario: return QStringLiteral("scenario");
    }
    return {};
}

///
/// \brief Parses the stored name of a node kind.
/// \param key Stored name.
/// \param kind Receives the kind.
/// \return False for an unknown name.
///
bool kindFromKey(const QString &key, NodeDefinition::Kind &kind)
{
    for (NodeDefinition::Kind candidate : { NodeDefinition::Kind::Folder, NodeDefinition::Kind::Object,
                                            NodeDefinition::Kind::Variable, NodeDefinition::Kind::Method }) {
        if (kindKey(candidate) == key) {
            kind = candidate;
            return true;
        }
    }
    return false;
}

///
/// \brief Returns the stored key of a value quality.
/// \param quality Quality to name.
/// \return Snake-case name of the status code, e.g. "good" or "bad_sensor_failure".
///
QString qualityKey(VariableInfo::Quality quality)
{
    using Q = VariableInfo::Quality;
    switch (quality) {
    case Q::Good:                                    return QStringLiteral("good");
    case Q::GoodLocalOverride:                       return QStringLiteral("good_local_override");
    case Q::Uncertain:                               return QStringLiteral("uncertain");
    case Q::UncertainNoCommunicationLastUsableValue: return QStringLiteral("uncertain_no_communication_last_usable_value");
    case Q::UncertainLastUsableValue:                return QStringLiteral("uncertain_last_usable_value");
    case Q::UncertainSubstituteValue:                return QStringLiteral("uncertain_substitute_value");
    case Q::UncertainInitialValue:                   return QStringLiteral("uncertain_initial_value");
    case Q::UncertainSensorNotAccurate:              return QStringLiteral("uncertain_sensor_not_accurate");
    case Q::UncertainEngineeringUnitsExceeded:       return QStringLiteral("uncertain_engineering_units_exceeded");
    case Q::UncertainSubNormal:                      return QStringLiteral("uncertain_sub_normal");
    case Q::Bad:                                     return QStringLiteral("bad");
    case Q::BadConfigurationError:                   return QStringLiteral("bad_configuration_error");
    case Q::BadNotConnected:                         return QStringLiteral("bad_not_connected");
    case Q::BadDeviceFailure:                        return QStringLiteral("bad_device_failure");
    case Q::BadSensorFailure:                        return QStringLiteral("bad_sensor_failure");
    case Q::BadOutOfService:                         return QStringLiteral("bad_out_of_service");
    case Q::BadNoCommunication:                      return QStringLiteral("bad_no_communication");
    case Q::BadWaitingForInitialData:                return QStringLiteral("bad_waiting_for_initial_data");
    }
    return {};
}

///
/// \brief Parses a stored value quality.
/// \param key Stored key.
/// \param quality Receives the quality when the key is known.
/// \return False for an unknown key.
///
bool qualityFromKey(const QString &key, VariableInfo::Quality &quality)
{
    for (VariableInfo::Quality candidate : VariableInfo::qualities()) {
        if (qualityKey(candidate) == key) {
            quality = candidate;
            return true;
        }
    }
    return false;
}

///
/// \brief Converts a variable value to JSON.
/// \param value Value of a supported data type.
/// \return Boolean, string or number; DateTime values as ISO 8601 text.
///
QJsonValue valueToJson(const QVariant &value)
{
    switch (value.typeId()) {
    case QMetaType::Bool:      return value.toBool();
    case QMetaType::QString:   return value.toString();
    case QMetaType::QDateTime: return value.toDateTime().toString(Qt::ISODateWithMs);
    default:                   return value.isValid() ? QJsonValue(value.toDouble()) : QJsonValue();
    }
}

///
/// \brief Converts a stored value to a data type.
/// \param json Stored value; undefined yields the type default.
/// \param dataType Built-in data type name.
/// \return Value of the matching Qt type.
///
QVariant valueFromJson(const QJsonValue &json, const QString &dataType)
{
    if (json.isUndefined() || json.isNull())
        return ValueCast::defaultValue(dataType);
    if (dataType == QLatin1String("Boolean"))
        return json.toBool();
    if (dataType == QLatin1String("String"))
        return json.toString();
    if (dataType == QLatin1String("DateTime"))
        return QDateTime::fromString(json.toString(), Qt::ISODateWithMs);
    return ValueCast::fromDouble(json.toDouble(), dataType);
}

///
/// \brief Serializes simulation settings.
/// \param simulation Settings to write.
/// \return JSON object.
///
QJsonObject simulationToJson(const SimulationSettings &simulation)
{
    QJsonObject json {
        { QStringLiteral("function"), SignalGenerator::key(simulation.function) },
        { QStringLiteral("intervalMs"), simulation.intervalMs },
        { QStringLiteral("periodMs"), simulation.periodMs },
        { QStringLiteral("amplitude"), simulation.amplitude },
        { QStringLiteral("offset"), simulation.offset },
    };
    if (!simulation.values.isEmpty())
        json.insert(QStringLiteral("values"), QJsonArray::fromStringList(simulation.values));
    return json;
}

///
/// \brief Serializes alarm settings; limits are stored only when they apply.
/// \param alarm Settings to write.
/// \return JSON object.
///
QJsonObject alarmToJson(const AlarmSettings &alarm)
{
    QJsonObject json {
        { QStringLiteral("severity"), alarm.severity },
        { QStringLiteral("normalValue"), alarm.normalValue },
    };
    for (const auto &[key, enabled, limit] : { std::tuple { "highHigh", alarm.highHighEnabled, alarm.highHigh },
                                               std::tuple { "high", alarm.highEnabled, alarm.high },
                                               std::tuple { "low", alarm.lowEnabled, alarm.low },
                                               std::tuple { "lowLow", alarm.lowLowEnabled, alarm.lowLow } }) {
        if (enabled)
            json.insert(QLatin1String(key), limit);
    }
    return json;
}

///
/// \brief Parses alarm settings; a stored limit enables it.
/// \param json Stored settings.
/// \return Enabled alarm settings.
///
AlarmSettings alarmFromJson(const QJsonObject &json)
{
    AlarmSettings alarm;
    alarm.enabled = true;
    alarm.severity = json.value(QStringLiteral("severity")).toInt(alarm.severity);
    alarm.normalValue = json.value(QStringLiteral("normalValue")).toBool();
    alarm.highHighEnabled = json.contains(QStringLiteral("highHigh"));
    alarm.highHigh = json.value(QStringLiteral("highHigh")).toDouble();
    alarm.highEnabled = json.contains(QStringLiteral("high"));
    alarm.high = json.value(QStringLiteral("high")).toDouble();
    alarm.lowEnabled = json.contains(QStringLiteral("low"));
    alarm.low = json.value(QStringLiteral("low")).toDouble();
    alarm.lowLowEnabled = json.contains(QStringLiteral("lowLow"));
    alarm.lowLow = json.value(QStringLiteral("lowLow")).toDouble();
    return alarm;
}

///
/// \brief Serializes the selected source and its editable settings.
/// \param source Source to store.
/// \return Source object with a stable kind identifier.
///
QJsonObject sourceToJson(const MethodValueSource &source)
{
    static const QStringList kinds = { QStringLiteral("constant"), QStringLiteral("input"),
                                       QStringLiteral("variable"), QStringLiteral("simulation") };
    return { { QStringLiteral("kind"), kinds.value(int(source.kind)) },
             { QStringLiteral("value"), source.value },
             { QStringLiteral("inputIndex"), source.inputIndex },
             { QStringLiteral("variableId"), source.variableId },
             { QStringLiteral("simulation"), simulationToJson(source.simulation) } };
}

/// \brief Serializes value sources and ordered assignments alongside legacy constant responses.
QJsonObject responseToJson(const MethodResponse &response)
{
    QJsonObject json {
        { QStringLiteral("status"), MethodStatuses::name(response.statusCode) },
        { QStringLiteral("outputs"), QJsonArray::fromStringList(response.outputs) },
    };
    QJsonArray sources;
    for (const MethodValueSource &source : response.sources)
        sources.append(sourceToJson(source));
    if (!sources.isEmpty())
        json.insert(QStringLiteral("sources"), sources);
    QJsonArray actions;
    for (const MethodSetAction &action : response.actions)
        actions.append(QJsonObject { { QStringLiteral("type"), QStringLiteral("set") },
                                    { QStringLiteral("enabled"), action.enabled },
                                    { QStringLiteral("targetId"), action.targetId },
                                    { QStringLiteral("source"), sourceToJson(action.source) } });
    if (!actions.isEmpty())
        json.insert(QStringLiteral("actions"), actions);
    return json;
}

/// \brief Serializes the editable signature of a project scenario method.
QJsonArray argumentsToJson(const QList<ArgumentInfo> &arguments)
{
    QJsonArray array;
    for (const ArgumentInfo &argument : arguments)
        array.append(QJsonObject { { QStringLiteral("name"), argument.name },
                                   { QStringLiteral("dataType"), argument.valueType },
                                   { QStringLiteral("array"), argument.array },
                                   { QStringLiteral("description"), argument.description } });
    return array;
}

/// \brief Serializes a project node with the settings appropriate to its kind.
QJsonObject nodeToJson(const NodeDefinition &node)
{
    QJsonObject json {
        { QStringLiteral("kind"), kindKey(node.kind) },
        { QStringLiteral("browseName"), node.browseName },
        { QStringLiteral("nodeId"), node.nodeId },
        { QStringLiteral("icon"), node.icon },
    };
    if (!node.typeDefinition.isEmpty() && node.kind != NodeDefinition::Kind::Method)
        json.insert(QStringLiteral("typeDefinition"), node.typeDefinition);
    if (node.declared)
        json.insert(QStringLiteral("declared"), true);
    if (node.kind == NodeDefinition::Kind::Variable) {
        json.insert(QStringLiteral("dataType"), node.dataType);
        json.insert(QStringLiteral("access"), node.access);
        if (node.initialValue.isValid())
            json.insert(QStringLiteral("initialValue"), valueToJson(node.initialValue));
        if (node.arrayLength > 0)
            json.insert(QStringLiteral("arrayLength"), node.arrayLength);
        json.insert(QStringLiteral("quality"), qualityKey(node.quality));
        json.insert(QStringLiteral("simulation"), simulationToJson(node.simulation));
        if (node.alarm.enabled)
            json.insert(QStringLiteral("alarm"), alarmToJson(node.alarm));
        if (node.historizing)
            json.insert(QStringLiteral("historizing"), true);
        if (!node.properties.isEmpty()) {
            QJsonObject properties;
            for (auto it = node.properties.cbegin(); it != node.properties.cend(); ++it)
                properties.insert(it.key(), it.value());
            json.insert(QStringLiteral("properties"), properties);
        }
    } else if (node.kind == NodeDefinition::Kind::Method) {
        json.insert(QStringLiteral("action"), methodKey(node.method));
        if (node.method == NodeDefinition::MethodAction::Scenario) {
            json.insert(QStringLiteral("inputArguments"), argumentsToJson(node.inputs));
            json.insert(QStringLiteral("outputArguments"), argumentsToJson(node.outputs));
            json.insert(QStringLiteral("response"), responseToJson(node.response));
        }
    } else {
        QJsonArray children;
        for (const NodeDefinition &child : node.children)
            children.append(nodeToJson(child));
        json.insert(QStringLiteral("children"), children);
    }
    return json;
}

///
/// \brief Serializes the settings of a model variable.
/// \param variable Settings to write.
/// \return Variable node object with the namespace URI.
///
QJsonObject modelVariableToJson(const ModelVariable &variable)
{
    QJsonObject json = nodeToJson(variable.variable);
    json.insert(QStringLiteral("namespaceUri"), variable.namespaceUri);
    return json;
}

///
/// \brief Serializes the answer of a model method.
/// \param method Settings to write.
/// \return Object with the namespace URI, the node id within it, the status name and the output texts.
///
QJsonObject modelMethodToJson(const ModelMethod &method)
{
    QJsonObject json = responseToJson(method.response);
    json.insert(QStringLiteral("namespaceUri"), method.namespaceUri);
    json.insert(QStringLiteral("nodeId"), method.identifier);
    return json;
}

///
/// \brief Serializes an endpoint; a host that is the local machine name is marked as such.
/// \param endpoint Endpoint to write.
/// \return JSON object.
///
QJsonObject endpointToJson(const EndpointInfo &endpoint)
{
    return {
        { QStringLiteral("protocol"), endpoint.protocol },
        { QStringLiteral("hostname"), endpoint.hostname },
        { QStringLiteral("machineHostname"), endpoint.hostname == QSysInfo::machineHostName() },
        { QStringLiteral("port"), endpoint.port },
        { QStringLiteral("path"), endpoint.path },
        { QStringLiteral("securityPolicy"), endpoint.securityPolicy },
        { QStringLiteral("securityMode"), endpoint.securityMode },
        { QStringLiteral("enabled"), endpoint.enabled },
        { QStringLiteral("allowAnonymous"), endpoint.allowAnonymous },
        { QStringLiteral("usernamePassword"), endpoint.usernamePassword },
        { QStringLiteral("userCertificate"), endpoint.userCertificate },
        // Key of the former "Require Client Certificate" option, kept so existing projects load unchanged.
        { QStringLiteral("requireClientCertificate"), endpoint.trustedClientsOnly },
    };
}

///
/// \brief Parses an endpoint; missing fields keep their defaults.
/// \param json Stored endpoint.
/// \return Endpoint; a host saved as the machine name becomes the name of the computer that loads it.
///
EndpointInfo endpointFromJson(const QJsonObject &json)
{
    EndpointInfo endpoint;
    endpoint.protocol = json.value(QStringLiteral("protocol")).toString(QStringLiteral("opc.tcp"));
    if (!json.value(QStringLiteral("machineHostname")).toBool())
        endpoint.hostname = json.value(QStringLiteral("hostname")).toString(endpoint.hostname);
    endpoint.port = json.value(QStringLiteral("port")).toInt(endpoint.port);
    endpoint.path = json.value(QStringLiteral("path")).toString();
    endpoint.securityPolicy = json.value(QStringLiteral("securityPolicy")).toString(QStringLiteral("None"));
    endpoint.securityMode = json.value(QStringLiteral("securityMode")).toString(QStringLiteral("None"));
    endpoint.enabled = json.value(QStringLiteral("enabled")).toBool(endpoint.enabled);
    endpoint.allowAnonymous = json.value(QStringLiteral("allowAnonymous")).toBool(endpoint.allowAnonymous);
    endpoint.usernamePassword = json.value(QStringLiteral("usernamePassword")).toBool(endpoint.usernamePassword);
    endpoint.userCertificate = json.value(QStringLiteral("userCertificate")).toBool(endpoint.userCertificate);
    endpoint.trustedClientsOnly =
        json.value(QStringLiteral("requireClientCertificate")).toBool(endpoint.trustedClientsOnly);
    return endpoint;
}

///
/// \brief Parses a user account.
/// \param json Stored account, or a format 1 endpoint holding its login.
/// \return Account; the user name is empty when none is stored.
///
UserAccount userFromJson(const QJsonObject &json)
{
    return { json.value(QStringLiteral("username")).toString(), json.value(QStringLiteral("password")).toString() };
}

///
/// \brief Adds a user account unless its name is empty or already listed.
/// \param users Accounts to extend.
/// \param user Account to add.
///
void addUser(QList<UserAccount> &users, const UserAccount &user)
{
    if (user.username.isEmpty())
        return;
    for (const UserAccount &existing : std::as_const(users)) {
        if (existing.username == user.username)
            return;
    }
    users.append(user);
}

///
/// \brief Parses the node tree of a project and reports the first invalid node.
///
class NodeReader
{
    Q_DECLARE_TR_FUNCTIONS(NodeReader)

public:
    bool read(const QJsonArray &array, const QString &path, QList<NodeDefinition> &nodes);
    bool readModelVariables(const QJsonArray &array, const QString &path, QList<ModelVariable> &variables);
    bool readModelMethods(const QJsonArray &array, const QString &path, QList<ModelMethod> &methods);
    QString error() const { return _error; }

private:
    bool readSource(const QJsonValue &value, const QString &path, MethodValueSource &source, bool enabled = true);
    bool readResponse(const QJsonObject &json, const QString &path, MethodResponse &response);
    bool readArguments(const QJsonValue &value, const QString &path, QList<ArgumentInfo> &arguments);
    bool readNode(const QJsonObject &json, const QString &path, NodeDefinition &node);
    bool readVariable(const QJsonObject &json, const QString &path, NodeDefinition &node);
    bool fail(const QString &path, const QString &message);

    QSet<QString> _nodeIds;
    QString _error;
};

///
/// \brief Parses an array of nodes.
/// \param array Stored nodes.
/// \param path Location of the array for error messages, e.g. "nodes[0].children".
/// \param nodes Receives the parsed nodes.
/// \return False when a node is invalid; error() tells why.
///
bool NodeReader::read(const QJsonArray &array, const QString &path, QList<NodeDefinition> &nodes)
{
    for (qsizetype index = 0; index < array.size(); ++index) {
        NodeDefinition node;
        if (!readNode(array.at(index).toObject(), QStringLiteral("%1[%2]").arg(path).arg(index), node))
            return false;
        nodes.append(node);
    }
    return true;
}

///
/// \brief Parses the settings of model variables.
/// \param array Stored settings.
/// \param path Location of the array for error messages.
/// \param variables Receives the parsed settings.
/// \return False when settings are invalid, lack the namespace URI or repeat a variable; error() tells why.
///
bool NodeReader::readModelVariables(const QJsonArray &array, const QString &path, QList<ModelVariable> &variables)
{
    QSet<QString> keys;
    for (qsizetype index = 0; index < array.size(); ++index) {
        const QString itemPath = QStringLiteral("%1[%2]").arg(path).arg(index);
        const QJsonObject json = array.at(index).toObject();
        ModelVariable variable;
        variable.namespaceUri = json.value(QStringLiteral("namespaceUri")).toString();
        if (variable.namespaceUri.isEmpty())
            return fail(itemPath, tr("namespace URI is empty"));
        // Identifiers repeat across model namespaces, so only the URI and identifier together must be unique.
        _nodeIds.clear();
        if (!readNode(json, itemPath, variable.variable))
            return false;
        if (variable.variable.kind != NodeDefinition::Kind::Variable)
            return fail(itemPath, tr("model settings belong to a variable"));
        if (variable.variable.nodeId.isEmpty())
            return fail(itemPath, tr("node id is empty"));
        if (!json.contains(QStringLiteral("initialValue")))
            variable.variable.initialValue = QVariant();
        const QString key = variable.namespaceUri + QLatin1Char('\n') + variable.variable.nodeId;
        if (keys.contains(key))
            return fail(itemPath, tr("the variable has settings more than once"));
        keys.insert(key);
        variables.append(variable);
    }
    return true;
}

///
/// \brief Parses the answers of model methods.
/// \param array Stored settings.
/// \param path Location of the array for error messages.
/// \param methods Receives the parsed settings.
/// \return False when settings lack the namespace URI or node id, name an unknown status or repeat a method;
///         error() tells why.
///
bool NodeReader::readModelMethods(const QJsonArray &array, const QString &path, QList<ModelMethod> &methods)
{
    QSet<QString> keys;
    for (qsizetype index = 0; index < array.size(); ++index) {
        const QString itemPath = QStringLiteral("%1[%2]").arg(path).arg(index);
        const QJsonObject json = array.at(index).toObject();
        ModelMethod method;
        method.namespaceUri = json.value(QStringLiteral("namespaceUri")).toString();
        if (method.namespaceUri.isEmpty())
            return fail(itemPath, tr("namespace URI is empty"));
        method.identifier = json.value(QStringLiteral("nodeId")).toString();
        if (method.identifier.isEmpty())
            return fail(itemPath, tr("node id is empty"));
        if (!readResponse(json, itemPath, method.response))
            return false;
        const QString key = method.namespaceUri + QLatin1Char('\n') + method.identifier;
        if (keys.contains(key))
            return fail(itemPath, tr("the method has settings more than once"));
        keys.insert(key);
        methods.append(method);
    }
    return true;
}

///
/// \brief Parses a source and rejects malformed settings before they can change variable values.
/// \param value Stored source object.
/// \param path Source location for diagnostics.
/// \param source Receives the parsed settings.
/// \return False when the source structure or settings are invalid.
///
bool NodeReader::readSource(const QJsonValue &value, const QString &path, MethodValueSource &source, bool enabled)
{
    if (!value.isObject())
        return fail(path, tr("method source must be an object"));
    const QJsonObject json = value.toObject();
    static const QStringList kinds = { QStringLiteral("constant"), QStringLiteral("input"),
                                       QStringLiteral("variable"), QStringLiteral("simulation") };
    const int kind = kinds.indexOf(json.value(QStringLiteral("kind")).toString());
    if (kind < 0)
        return fail(path, tr("unknown method value source"));
    source.kind = MethodValueSource::Kind(kind);
    for (const QString &key : { QStringLiteral("value"), QStringLiteral("variableId") }) {
        if (json.contains(key) && !json.value(key).isString())
            return fail(path, tr("source text must be a string"));
    }
    source.value = json.value(QStringLiteral("value")).toString();
    source.inputIndex = json.value(QStringLiteral("inputIndex")).toInt(-1);
    source.variableId = json.value(QStringLiteral("variableId")).toString();
    if (enabled && source.kind == MethodValueSource::Kind::Input && source.inputIndex < 0)
        return fail(path, tr("input argument index must be nonnegative"));
    if (enabled && source.kind == MethodValueSource::Kind::Variable && source.variableId.isEmpty())
        return fail(path, tr("source variable is empty"));
    if (json.contains(QStringLiteral("simulation")) || source.kind == MethodValueSource::Kind::Simulation) {
        const QJsonObject simulation = json.value(QStringLiteral("simulation")).toObject();
        for (const QString &key : { QStringLiteral("amplitude"), QStringLiteral("offset") }) {
            if (simulation.contains(key) && !simulation.value(key).isDouble())
                return fail(path, tr("simulation parameter must be a number"));
        }
        bool known = false;
        source.simulation.function = SignalGenerator::fromKey(simulation.value(QStringLiteral("function")).toString(QStringLiteral("none")), &known);
        source.simulation.intervalMs = simulation.value(QStringLiteral("intervalMs")).toInt(1000);
        source.simulation.periodMs = simulation.value(QStringLiteral("periodMs")).toInt(10000);
        source.simulation.amplitude = simulation.value(QStringLiteral("amplitude")).toDouble();
        source.simulation.offset = simulation.value(QStringLiteral("offset")).toDouble();
        for (const QJsonValue &entry : simulation.value(QStringLiteral("values")).toArray())
            source.simulation.values.append(entry.toString());
        if (!known || (enabled && source.kind == MethodValueSource::Kind::Simulation
            && (source.simulation.function == SimulationFunction::None
                || source.simulation.intervalMs < 1 || source.simulation.periodMs < 1)))
            return fail(path, tr("invalid method simulation settings"));
    }
    return true;
}

/// \brief Parses response status, legacy constants, typed sources and SET actions.
bool NodeReader::readResponse(const QJsonObject &json, const QString &path, MethodResponse &response)
{
    const QString status = json.value(QStringLiteral("status")).toString(QStringLiteral("Good"));
    if (!MethodStatuses::fromName(status, response.statusCode))
        return fail(path, tr("unknown status '%1'").arg(status));
    for (const QJsonValue &output : json.value(QStringLiteral("outputs")).toArray())
        response.outputs.append(output.toString());
    for (const QString &key : { QStringLiteral("sources"), QStringLiteral("actions") }) {
        if (json.contains(key) && !json.value(key).isArray())
            return fail(path + QLatin1Char('.') + key, tr("expected an array"));
    }
    const QJsonArray sources = json.value(QStringLiteral("sources")).toArray();
    for (qsizetype index = 0; index < sources.size(); ++index) {
        MethodValueSource source;
        if (!readSource(sources.at(index), QStringLiteral("%1.sources[%2]").arg(path).arg(index), source))
            return false;
        response.sources.append(source);
    }
    const QJsonArray actions = json.value(QStringLiteral("actions")).toArray();
    for (qsizetype index = 0; index < actions.size(); ++index) {
        const QString actionPath = QStringLiteral("%1.actions[%2]").arg(path).arg(index);
        const QJsonObject actionJson = actions.at(index).toObject();
        if (actionJson.value(QStringLiteral("type")).toString() != QLatin1String("set"))
            return fail(actionPath, tr("unknown method action"));
        MethodSetAction action;
        if (actionJson.contains(QStringLiteral("enabled")) && !actionJson.value(QStringLiteral("enabled")).isBool())
            return fail(actionPath, tr("action enabled flag must be a boolean"));
        if (!actionJson.value(QStringLiteral("targetId")).isString())
            return fail(actionPath, tr("target variable must be a string"));
        action.enabled = actionJson.value(QStringLiteral("enabled")).toBool(true);
        action.targetId = actionJson.value(QStringLiteral("targetId")).toString();
        if (action.enabled && action.targetId.isEmpty())
            return fail(actionPath, tr("target variable is empty"));
        if (!readSource(actionJson.value(QStringLiteral("source")), actionPath + QStringLiteral(".source"), action.source, action.enabled))
            return false;
        response.actions.append(action);
    }
    return true;
}

/// \brief Parses an editable signature without requiring a running server.
bool NodeReader::readArguments(const QJsonValue &value, const QString &path, QList<ArgumentInfo> &arguments)
{
    if (!value.isArray())
        return fail(path, tr("expected an argument array"));
    QSet<QString> names;
    for (const QJsonValue &entry : value.toArray()) {
        const QJsonObject json = entry.toObject();
        ArgumentInfo argument;
        argument.name = json.value(QStringLiteral("name")).toString();
        argument.valueType = json.value(QStringLiteral("dataType")).toString();
        argument.array = json.value(QStringLiteral("array")).toBool();
        argument.dataType = argument.valueType + (argument.array ? QStringLiteral("[]") : QString());
        argument.description = json.value(QStringLiteral("description")).toString();
        if (argument.name.trimmed().isEmpty() || names.contains(argument.name))
            return fail(path, tr("argument names must be nonempty and unique"));
        if (!ValueCast::isSupported(argument.valueType))
            return fail(path, tr("unsupported argument type '%1'").arg(argument.valueType));
        names.insert(argument.name);
        arguments.append(argument);
    }
    return true;
}

/// \brief Parses a project node and reports its first invalid field.
bool NodeReader::readNode(const QJsonObject &json, const QString &path, NodeDefinition &node)
{
    const QString kind = json.value(QStringLiteral("kind")).toString();
    if (!kindFromKey(kind, node.kind))
        return fail(path, tr("unknown node kind '%1'").arg(kind));

    node.browseName = json.value(QStringLiteral("browseName")).toString();
    if (node.browseName.isEmpty())
        return fail(path, tr("browse name is empty"));

    node.nodeId = json.value(QStringLiteral("nodeId")).toString();
    if (!node.nodeId.isEmpty()) {
        if (_nodeIds.contains(node.nodeId))
            return fail(path, tr("node id '%1' is used more than once").arg(node.nodeId));
        _nodeIds.insert(node.nodeId);
    }
    node.icon = json.value(QStringLiteral("icon")).toString();
    if (node.kind != NodeDefinition::Kind::Method)
        node.typeDefinition = json.value(QStringLiteral("typeDefinition")).toString();
    node.declared = json.value(QStringLiteral("declared")).toBool(false);

    if (node.kind == NodeDefinition::Kind::Variable)
        return readVariable(json, path, node);
    if (node.kind == NodeDefinition::Kind::Method) {
        const QString action = json.value(QStringLiteral("action")).toString();
        for (auto candidate : { NodeDefinition::MethodAction::Reset, NodeDefinition::MethodAction::SetValue,
                                NodeDefinition::MethodAction::Scenario }) {
            if (methodKey(candidate) == action) {
                node.method = candidate;
                if (candidate == NodeDefinition::MethodAction::Scenario)
                    return readArguments(json.value(QStringLiteral("inputArguments")), path + QStringLiteral(".inputArguments"), node.inputs)
                        && readArguments(json.value(QStringLiteral("outputArguments")), path + QStringLiteral(".outputArguments"), node.outputs)
                        && readResponse(json.value(QStringLiteral("response")).toObject(), path + QStringLiteral(".response"), node.response);
                return true;
            }
        }
        return fail(path, tr("unknown method action '%1'").arg(action));
    }
    return read(json.value(QStringLiteral("children")).toArray(), path + QStringLiteral(".children"),
                node.children);
}

///
/// \brief Parses the variable fields of a node.
/// \param json Stored node.
/// \param path Location of the node for error messages.
/// \param node Variable receiving the fields.
/// \return False for an unsupported data type, access level, quality, simulation function or alarm.
///
bool NodeReader::readVariable(const QJsonObject &json, const QString &path, NodeDefinition &node)
{
    node.dataType = json.value(QStringLiteral("dataType")).toString(node.dataType);
    if (!ValueCast::isSupported(node.dataType))
        return fail(path, tr("unsupported data type '%1'").arg(node.dataType));

    node.access = canonicalAccess(json.value(QStringLiteral("access")).toString(node.access));
    if (!kAccessLevels.contains(node.access))
        return fail(path, tr("unknown access level '%1'").arg(node.access));

    node.initialValue = valueFromJson(json.value(QStringLiteral("initialValue")), node.dataType);
    node.arrayLength = json.value(QStringLiteral("arrayLength")).toInt(0);
    if (node.arrayLength < 0 || node.arrayLength > kMaxArrayLength)
        return fail(path, tr("array length %1 is outside 0..%2").arg(node.arrayLength).arg(kMaxArrayLength));

    const QString quality = json.value(QStringLiteral("quality")).toString(qualityKey(node.quality));
    if (!qualityFromKey(quality, node.quality))
        return fail(path, tr("unknown quality '%1'").arg(quality));

    node.historizing = json.value(QStringLiteral("historizing")).toBool(false);
    const QJsonObject properties = json.value(QStringLiteral("properties")).toObject();
    for (auto it = properties.constBegin(); it != properties.constEnd(); ++it)
        node.properties.insert(it.key(), it.value().toString());

    const QJsonObject simulation = json.value(QStringLiteral("simulation")).toObject();
    const QString function = simulation.value(QStringLiteral("function")).toString(QStringLiteral("none"));
    bool known = false;
    node.simulation.function = SignalGenerator::fromKey(function, &known);
    if (!known)
        return fail(path, tr("unknown simulation function '%1'").arg(function));
    node.simulation.intervalMs = simulation.value(QStringLiteral("intervalMs")).toInt(node.simulation.intervalMs);
    node.simulation.periodMs = simulation.value(QStringLiteral("periodMs")).toInt(node.simulation.periodMs);
    node.simulation.amplitude = simulation.value(QStringLiteral("amplitude")).toDouble();
    node.simulation.offset = simulation.value(QStringLiteral("offset")).toDouble();
    const QJsonArray values = simulation.value(QStringLiteral("values")).toArray();
    for (const QJsonValue &value : values)
        node.simulation.values.append(value.toString());
    if (json.contains(QStringLiteral("alarm"))) {
        node.alarm = alarmFromJson(json.value(QStringLiteral("alarm")).toObject());
        const QString problem = AlarmRules::problem(node.alarm, node.dataType, node.arrayLength);
        if (!problem.isEmpty())
            return fail(path, problem);
    }
    return true;
}

///
/// \brief Records why reading stopped.
/// \param path Location of the invalid node.
/// \param message Problem description.
/// \return Always false, so callers can return it directly.
///
bool NodeReader::fail(const QString &path, const QString &message)
{
    _error = QStringLiteral("%1: %2").arg(path, message);
    return false;
}

///
/// \brief Builds a failed load result.
/// \param error Reason.
/// \return Result carrying only the error.
///
ProjectFile::LoadResult failure(const QString &error)
{
    ProjectFile::LoadResult result;
    result.error = error;
    return result;
}

}

namespace ProjectFile {

namespace {
///
/// \brief Preserves blank lines and the final newline for source control.
///
QJsonArray scriptsToJson(const QList<ScriptDefinition> &scripts)
{
    QJsonArray result;
    const auto types = QMetaEnum::fromType<ScriptDefinition::Trigger>();
    for (const auto &script : scripts) {
        QString type = QString::fromLatin1(types.valueToKey(script.trigger));
        type[0] = type.at(0).toLower();
        QJsonObject trigger { { "type", type } };
        if (script.trigger == ScriptDefinition::Periodic)
            trigger["intervalMs"] = script.intervalMs;
        if (script.trigger >= ScriptDefinition::OnWrite)
            trigger["nodeId"] = script.nodeId;
        result.append(QJsonObject {
            { "id", script.id.toString(QUuid::WithoutBraces) }, { "name", script.name },
            { "description", script.description }, { "enabled", script.enabled },
            { "trigger", trigger }, { "source", QJsonArray::fromStringList(script.source.split('\n')) }
        });
    }
    return result;
}

///
/// \brief Validates persistent bindings before any JavaScript engine is created.
///
bool readScripts(const QJsonValue &value, QList<ScriptDefinition> &scripts)
{
    if (!value.isArray())
        return false;
    QSet<QUuid> ids;
    const auto types = QMetaEnum::fromType<ScriptDefinition::Trigger>();
    for (const auto entry : value.toArray()) {
        const auto object = entry.toObject();
        ScriptDefinition script;
        script.id = QUuid(object["id"].toString());
        script.name = object["name"].toString();
        script.description = object["description"].toString();
        script.enabled = object["enabled"].toBool();
        const auto trigger = object["trigger"].toObject();
        QString type = trigger["type"].toString();
        if (script.id.isNull() || ids.contains(script.id) || script.name.trimmed().isEmpty()
            || !object["enabled"].isBool() || !object["source"].isArray() || type.isEmpty())
            return false;
        ids.insert(script.id);
        type[0] = type.at(0).toUpper();
        const int key = types.keyToValue(type.toLatin1().constData());
        if (key < 0)
            return false;
        script.trigger = static_cast<ScriptDefinition::Trigger>(key);
        if (script.trigger == ScriptDefinition::Periodic) {
            script.intervalMs = trigger["intervalMs"].toInt();
            if (script.intervalMs < 1)
                return false;
        }
        if (script.trigger >= ScriptDefinition::OnWrite) {
            script.nodeId = trigger["nodeId"].toString();
            if (script.nodeId.trimmed().isEmpty())
                return false;
        }
        QStringList lines;
        for (const auto line : object["source"].toArray()) {
            if (!line.isString())
                return false;
            lines.append(line.toString());
        }
        script.source = lines.join('\n');
        scripts.append(script);
    }
    return true;
}

}

///
/// \brief Returns the file name filter of project files for file dialogs.
/// \return Filter such as "OpenUaSim project (*.ouasim)".
///
QString fileFilter()
{
    return tr("OpenUaSim project (*.ouasim)");
}

///
/// \brief Serializes a project to JSON.
/// \param project Project to write.
/// \return Indented JSON document.
///
QByteArray toJson(const ProjectConfig &project)
{
    QJsonArray endpoints;
    for (const EndpointInfo &endpoint : project.endpoints)
        endpoints.append(endpointToJson(endpoint));

    QJsonArray users;
    for (const UserAccount &user : project.users)
        users.append(QJsonObject { { QStringLiteral("username"), user.username },
                                   { QStringLiteral("password"), user.password } });

    QJsonArray nodes;
    for (const NodeDefinition &node : project.nodes)
        nodes.append(nodeToJson(node));

    QJsonArray modelVariables;
    for (const ModelVariable &variable : project.modelVariables)
        modelVariables.append(modelVariableToJson(variable));

    QJsonArray modelMethods;
    for (const ModelMethod &method : project.modelMethods)
        modelMethods.append(modelMethodToJson(method));

    const QJsonObject server {
        { QStringLiteral("applicationName"), project.server.applicationName },
        { QStringLiteral("applicationUri"), project.server.applicationUri },
        { QStringLiteral("maxSessions"), project.server.maxSessions },
        { QStringLiteral("historyMaxValues"), project.server.history.maxValues },
        { QStringLiteral("historyMaxAgeMinutes"), project.server.history.maxAgeMinutes },
        { QStringLiteral("discoveryRegistration"), project.server.discovery.enabled },
        { QStringLiteral("discoveryServerUrl"), project.server.discovery.url },
        { QStringLiteral("discoveryIntervalSeconds"), project.server.discovery.intervalSeconds },
        { QStringLiteral("discoveryVerifyCertificate"), project.server.discovery.verifyCertificate },
    };

    const QJsonObject root {
        { QStringLiteral("formatVersion"), kFormatVersion },
        { "scripts", scriptsToJson(project.scripts) },
        { QStringLiteral("server"), server },
        { QStringLiteral("endpoints"), endpoints },
        { QStringLiteral("users"), users },
        { QStringLiteral("nodes"), nodes },
        { QStringLiteral("nodeSetFiles"), QJsonArray::fromStringList(project.nodeSetFiles) },
        { QStringLiteral("modelVariables"), modelVariables },
        { QStringLiteral("modelMethods"), modelMethods },
    };
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

///
/// \brief Parses a project from JSON and validates it.
/// \param json Document produced by toJson().
/// \return Project, or the first problem found: malformed JSON, a newer format version,
///         an unknown node kind, data type, access level or simulation function, a duplicated
///         node id, model variable settings without a namespace URI or given twice, or a model method answer
///         with an unknown status or given twice.
///
LoadResult fromJson(const QByteArray &json)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError)
        return failure(tr("Malformed project file: %1").arg(parseError.errorString()));
    if (!document.isObject())
        return failure(tr("Malformed project file: the root is not an object"));

    const QJsonObject root = document.object();
    const int version = root.value(QStringLiteral("formatVersion")).toInt(0);
    if (version < 1)
        return failure(tr("Not an OpenUaSim project file"));
    if (version > kFormatVersion)
        return failure(tr("The project was saved by a newer version of OpenUaSim (format %1)").arg(version));

    LoadResult result;
    ProjectConfig &project = result.project;
    if (version >= 4 && root.contains("scripts") && !readScripts(root["scripts"], project.scripts))
        return failure(tr("Invalid script at index %1").arg(project.scripts.size()));

    const QJsonObject server = root.value(QStringLiteral("server")).toObject();
    project.server.applicationName =
        server.value(QStringLiteral("applicationName")).toString(project.server.applicationName);
    project.server.applicationUri =
        server.value(QStringLiteral("applicationUri")).toString(project.server.applicationUri);
    project.server.maxSessions = server.value(QStringLiteral("maxSessions")).toInt(project.server.maxSessions);
    HistoryLimits &history = project.server.history;
    history.maxValues = server.value(QStringLiteral("historyMaxValues")).toInt(history.maxValues);
    history.maxAgeMinutes = server.value(QStringLiteral("historyMaxAgeMinutes")).toInt(history.maxAgeMinutes);
    DiscoveryRegistration &discovery = project.server.discovery;
    discovery.enabled = server.value(QStringLiteral("discoveryRegistration")).toBool(discovery.enabled);
    discovery.url = server.value(QStringLiteral("discoveryServerUrl")).toString(discovery.url);
    discovery.intervalSeconds =
        server.value(QStringLiteral("discoveryIntervalSeconds")).toInt(discovery.intervalSeconds);
    discovery.verifyCertificate =
        server.value(QStringLiteral("discoveryVerifyCertificate")).toBool(discovery.verifyCertificate);

    const QJsonArray users = root.value(QStringLiteral("users")).toArray();
    for (const QJsonValue &user : users)
        addUser(project.users, userFromJson(user.toObject()));

    const QJsonArray endpoints = root.value(QStringLiteral("endpoints")).toArray();
    for (const QJsonValue &endpoint : endpoints) {
        project.endpoints.append(endpointFromJson(endpoint.toObject()));
        // Format 1 kept one login on each endpoint; it joins the project's user accounts.
        addUser(project.users, userFromJson(endpoint.toObject()));
    }

    NodeReader reader;
    if (!reader.read(root.value(QStringLiteral("nodes")).toArray(), QStringLiteral("nodes"), project.nodes))
        return failure(tr("Invalid project file: %1").arg(reader.error()));

    const QJsonArray nodeSetFiles = root.value(QStringLiteral("nodeSetFiles")).toArray();
    for (const QJsonValue &file : nodeSetFiles)
        project.nodeSetFiles.append(file.toString());

    NodeReader modelReader;
    if (!modelReader.readModelVariables(root.value(QStringLiteral("modelVariables")).toArray(),
                                        QStringLiteral("modelVariables"), project.modelVariables))
        return failure(tr("Invalid project file: %1").arg(modelReader.error()));
    if (!modelReader.readModelMethods(root.value(QStringLiteral("modelMethods")).toArray(),
                                      QStringLiteral("modelMethods"), project.modelMethods))
        return failure(tr("Invalid project file: %1").arg(modelReader.error()));
    return result;
}

///
/// \brief Writes a project to a file, replacing it atomically.
/// \param project Project to write; its model paths are stored relative to the file's directory.
/// \param fileName Target path.
/// \param error Receives the reason on failure; may be null.
/// \return True when the file was written.
///
bool save(const ProjectConfig &project, const QString &fileName, QString *error)
{
    ProjectConfig stored = project;
    const QDir directory = QFileInfo(fileName).absoluteDir();
    for (QString &model : stored.nodeSetFiles)
        model = directory.relativeFilePath(model);

    QSaveFile file(fileName);
    if (file.open(QIODevice::WriteOnly) && file.write(toJson(stored)) >= 0 && file.commit())
        return true;
    if (error)
        *error = file.errorString();
    return false;
}

///
/// \brief Reads a project from a file.
/// \param fileName Path to read.
/// \return Project with absolute model paths, or the reason the file could not be opened or parsed.
///
LoadResult load(const QString &fileName)
{
    QFile file(fileName);
    if (!file.open(QIODevice::ReadOnly))
        return failure(tr("Cannot open '%1': %2").arg(fileName, file.errorString()));
    LoadResult result = fromJson(file.readAll());
    const QDir directory = QFileInfo(fileName).absoluteDir();
    for (QString &model : result.project.nodeSetFiles)
        model = QDir::cleanPath(directory.absoluteFilePath(model));
    return result;
}

}
