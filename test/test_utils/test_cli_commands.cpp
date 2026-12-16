#include <gtest/gtest.h>
#include <helpers/CLIHelpers.h>

static void checkCommand(const char* input, const char* expected) {
  char command[128];
  ASSERT_LT(strlen(input), sizeof(command));
  strcpy(command, input);
  EXPECT_STREQ(expected, mesh::normaliseCommand(command)) << input;
}

TEST(CLICommands, NormalisesKeywordsBeforeDispatch) {
  checkCommand(" \t BoArD  ", "board");
  checkCommand(" Get   WiFi.SSID \t", "get wifi.ssid");
  checkCommand("set Repeat off ", "set repeat off");
  checkCommand("SET  Repeat\tON ", "set repeat on");
  checkCommand("GPS Guard Accept  ", "gps guard accept");
  checkCommand("SeT Radio.RxGain ON ", "set radio.rxgain on");
  checkCommand(" Sensor GeT TempC ", "sensor get TempC");
  checkCommand(" \t ", "");
  checkCommand("", "");
}

TEST(CLICommands, PreservesArgumentsAndLiteralSpaces) {
  checkCommand("Set Name My  Node ", "set name My  Node");
  checkCommand("Set Name ON", "set name ON");
  checkCommand("Region Put NorthWest Home", "region put NorthWest Home");
  checkCommand("Set WiFi.pwd  My PaSS ", "set wifi.pwd  My PaSS ");
  checkCommand("Set WiFi.SSID My Net ", "set wifi.ssid My Net ");
  checkCommand("Password SeCreT ", "password SeCreT ");
  checkCommand("SET Guest.Password ", "set guest.password ");
  checkCommand("Room.Post Hello  World ", "room.post Hello  World ");
  checkCommand("Send My  Message ", "send My  Message ");
  checkCommand("Cat UserData/My File ", "cat UserData/My File ");
  checkCommand("Set Custom.Key On ", "set custom.key On");
}

TEST(CLICommands, EchoesPrefixUnchanged) {
  char command[] = "  aB|  Get Radio  ";
  char buffer[16];
  char* reply = buffer;
  EXPECT_STREQ("get radio", mesh::normaliseCommand(command, &reply));
  strcpy(reply, "OK");
  EXPECT_STREQ("aB|OK", buffer);
}
