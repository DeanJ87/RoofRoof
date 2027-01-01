#include "DriverLogic.h"

#include <cmath>

namespace SQM
{
    namespace Driver
    {
        Outputs outputsFor(Command command, uint8_t duty)
        {
            Outputs out;
            switch (command)
            {
            case Command::Forward:
                out.enable = true;
                out.rpwm = duty;
                break;
            case Command::Reverse:
                out.enable = true;
                out.lpwm = duty;
                break;
            case Command::Off:
            default:
                break;
            }
            return out;
        }

        Outputs physicalOutputs(const Outputs &logical, bool benchBuild)
        {
            if (benchBuild)
                return Outputs();
            return logical;
        }

        bool supplyAllowsDrive(float supplyVolts, float minSupplyVolts)
        {
            return std::isfinite(supplyVolts) && supplyVolts >= minSupplyVolts;
        }

        Outputs supplyGated(const Outputs &wanted, const Outputs &current, bool supplyOk)
        {
            if (anyOn(wanted) && !anyOn(current) && !supplyOk)
                return Outputs();
            return wanted;
        }
    } // namespace Driver
} // namespace SQM
