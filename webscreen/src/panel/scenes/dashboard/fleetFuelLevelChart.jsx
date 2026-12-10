import React from "react";

const FleetFuelLevelChart = ({ ApexGaugeChart, selectedData }) => {

  return (
    <>
      <ApexGaugeChart
        title="Fleet Fuel Level"
        value={selectedData?.fleetFuelLevel}
      />
    </>
  );
};

export default FleetFuelLevelChart;
