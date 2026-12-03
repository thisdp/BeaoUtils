#include "SerialCommandHandler.h"
#include <stdlib.h>
// 辅助函数：安全转换 string → long（无异常）
static bool safeStrtol(const String& s, long& out, int base = 10) {
    if (s.length() == 0) return false;
    char* endptr = nullptr;
    const char* cstr = s.c_str();
    // 0x/0X 前缀 → 十六进制；否则沿用传入 base（默认十进制）。
    // ★ 不用 base 0 自动识别：会把 "010" 当八进制，破坏既有十进制语义。
    int b = base;
    if (s.length() >= 2 && cstr[0] == '0' && (cstr[1] == 'x' || cstr[1] == 'X')) b = 16;
    errno = 0;  // 必须清零！
    long val = strtol(cstr, &endptr, b);
    if (errno == ERANGE || endptr == cstr || *endptr != '\0') return false;
    out = val;
    return true;
}

// 辅助函数：安全转换 string → unsigned long
static bool safeStrtoul(const String& s, unsigned long& out, int base = 10) {
    if (s.length() == 0) return false;
    char* endptr = nullptr;
    const char* cstr = s.c_str();
    // 0x/0X 前缀 → 十六进制；否则沿用传入 base（默认十进制）。
    // ★ 不用 base 0 自动识别：会把 "010" 当八进制，破坏既有十进制语义。
    int b = base;
    if (s.length() >= 2 && cstr[0] == '0' && (cstr[1] == 'x' || cstr[1] == 'X')) b = 16;
    errno = 0;
    unsigned long val = strtoul(cstr, &endptr, b);
    if (errno == ERANGE || endptr == cstr || *endptr != '\0') return false;
    out = val;
    return true;
}

// 辅助函数：安全转换 string → double（再转 float）
static bool safeAtof(const String& s, float& out) {
    if (s.length() == 0) return false;
    char* endptr = nullptr;
    const char* cstr = s.c_str();
    errno = 0;
    double val = strtod(cstr, &endptr);
    if (errno == ERANGE || endptr == cstr || *endptr != '\0') return false;
    out = static_cast<float>(val);
    return true;
}

bool SerialCommand::hasCommand(){
	return def != 0;
}
void SerialCommand::clear(){
	def = 0;
	blocks.clear();
}
bool SerialCommand::parseCommand(String cmdBuffer) {
	const char* s = cmdBuffer.c_str();
	uint32_t strLength = cmdBuffer.length();
	while (strLength) {
		//从末尾寻找最后一位有效参数
		char c = s[strLength - 1];
		if (c == ' ' || c == '\r' || c == '\n' || c == '\t') {
			strLength--;
			continue;
		}
		break;
	}
	if (strLength == 0) return false; //不存在有效命令
	uint32_t readIndex = 0;
	uint32_t startIndex = 0;
	while (readIndex <= strLength) {
		if (readIndex < strLength) {
			if (s[readIndex] == ' ') {
				blocks.push_back(cmdBuffer.substring(startIndex, readIndex));
				while (s[readIndex] == ' ' || s[readIndex] == '\t') {
					readIndex++;
					if (readIndex == strLength) return true; //解析完成
				}
				startIndex = readIndex;
			}
			else {
				readIndex++;
			}
		} else {
			blocks.push_back(cmdBuffer.substring(startIndex, readIndex));
			return true;
		}
	}
	return false;
}
const char *SerialCommand::getCommandName(){
	if(!hasCommand()) return "";
	return def->cmd;
}
const char *SerialCommand::getCommandDescription(){
	if(!hasCommand()) return "";
	return def->description;
}

//----------------------------------------------------------------

SerialCommandHandler::SerialCommandHandler(Stream *parSerial, Stream *parDebugSerial){
	serial = parSerial;
	debugSerial = parDebugSerial?parDebugSerial:parSerial;
	maxCommandTimeout = SCP_COMMAND_TIMEOUT_MILLIS;
	commandCount = 0;
	isReadingCommand = false;
	commandReadingUpdateTick = 0;
	clearSerialCommand();
}

bool SerialCommandHandler::addCommand(const char *cmd, const char * parDescription, SCP_Callback parFunction){
	if (commandCount>=SCP_COMMAND_ARRAY_MAX_SIZE-1){
		printfln("[SerialCommandHandler Error]Array of commands is full");
		return false;
	}
	commandsArray[commandCount].cmd = cmd;
	commandsArray[commandCount].description = parDescription;
	commandsArray[commandCount].cbFunction = parFunction;
	commandCount++;
	return true;
}

void SerialCommandHandler::errorMessage(const char * parErrorMessage){
	printfln("[SCP ERROR] %s", parErrorMessage);
}

Stream* SerialCommandHandler::getSerial(){
	return serial;
}

Stream* SerialCommandHandler::getDebugSerial(){
	return debugSerial;
}

void SerialCommandHandler::printCommandList(){
	printfln("\n-= Available commands =-");
	for (uint32_t i = 0; i <commandCount; i++)
		printfln("'%s' :\t%s",commandsArray[i].cmd,commandsArray[i].description);
	printfln("-----------------------");
}

void SerialCommandHandler::showCurrentCommand(bool showDescription){
	if(!currentCommand.hasCommand()){
		printfln("No Serial Command");
		return;
	}
	printfln("Serial Command > %s", currentCommand.getCommandName());
	if(showDescription) printfln(currentCommand.getCommandDescription());
}

void SerialCommandHandler::clearSerialCommand(){
	currentCommand.clear();
}

const char *SerialCommandHandler::getCurrentCommandName(){
	return currentCommand.getCommandName();
}

const char *SerialCommandHandler::getCurrentCommandDescription(){
	return currentCommand.getCommandDescription();
}

void SerialCommandHandler::update(){
	uint32_t ms = millis();
	while(serial->available()) {
		char newChar = serial->read();
		if(!isReadingCommand) currentCommand.clear();
		isReadingCommand = true;
		commandReadingUpdateTick = ms;
		commandReadBuffer += newChar;
		if(newChar == '\n'){
			if(currentCommand.parseCommand(commandReadBuffer)){
				if(processSerialCommand()){
					printfln("Serial Command > %s",currentCommand.getCommandName());
					currentCommand.def->cbFunction(*this);
				}else{
					printfln("Unknown Serial Command > %s",commandReadBuffer.c_str());
				}
			}else{
				printfln("Invalid Command");
			}
			commandReadBuffer = String("");
			isReadingCommand = false;
		}
	}
	if(isReadingCommand && ms-commandReadingUpdateTick >= maxCommandTimeout){
		commandReadBuffer = String("");
		isReadingCommand = false;
	}
}

bool SerialCommandHandler::processSerialCommand(){
	for(uint8_t i=0;i<commandCount;i++){
		if(currentCommand.blocks.at(0).equals(commandsArray[i].cmd)){	//查询匹配的命令
			currentCommand.def = &(commandsArray[i]);
			currentCommand.blocks.erase(currentCommand.blocks.begin());	//移除第一项（命令项）
			return true;
		}
	}
	return false;
}

bool SerialCommandHandler::getParameterInteger(int32_t index, int32_t &value) {
    if (!currentCommand.hasCommand()) return false;
    if (index >= static_cast<int32_t>(currentCommand.blocks.size())) return false;
    
    long temp;
    if (!safeStrtol(currentCommand.blocks.at(index), temp)) return false;
    // 可加范围检查（可选）
    if (temp < INT32_MIN || temp > INT32_MAX) return false;
    value = static_cast<int32_t>(temp);
    return true;
}

bool SerialCommandHandler::getParameterUnsignedInteger(int32_t index, uint32_t &value) {
    if (!currentCommand.hasCommand()) return false;
    if (index >= static_cast<int32_t>(currentCommand.blocks.size())) return false;
    
    unsigned long temp;
    if (!safeStrtoul(currentCommand.blocks.at(index), temp)) return false;
    // 检查是否超出 uint32_t 范围（防 ULONG_MAX > UINT32_MAX 的平台，如 64 位 ESP32）
    if (temp > UINT32_MAX) return false;
    value = static_cast<uint32_t>(temp);
    return true;
}

bool SerialCommandHandler::getParameterFloat(int32_t index, float &value) {
    if (!currentCommand.hasCommand()) return false;
    if (index >= static_cast<int32_t>(currentCommand.blocks.size())) return false;
    
    return safeAtof(currentCommand.blocks.at(index), value);
}

bool SerialCommandHandler::getParameterChar(int32_t index, char &value){
	if(!currentCommand.hasCommand()) return false;
	if(index >= ((int32_t)currentCommand.blocks.size())) return false;
	value = currentCommand.blocks.at(index)[0];
	return true;
}

bool SerialCommandHandler::getParameterString(int32_t index, String &value){
	if(!currentCommand.hasCommand()) return false;
	if(index >= ((int32_t)currentCommand.blocks.size())) return false;
	value = currentCommand.blocks.at(index);
	return true;
}