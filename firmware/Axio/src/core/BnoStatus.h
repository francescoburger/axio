#pragma once

namespace axio {

enum class Acquisition { Valid = 1, ZeroQuaternion = 0, ReadError = -1 };
enum class I2cRestart { Ok = 0, EndFailed = -1, BeginFailed = -2 };

}
