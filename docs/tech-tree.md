# The tech tree

The [skill tree](sandbox.md#the-skill-tree) drawn out: 87 nodes, of which 14 are ages, 17 crafts and
56 everything else. The data is `data/skill-tree/`, and these charts are drawn from it by hand, so a
change there is a change here.

An arrow runs from what is needed to what needs it, at tier 1 unless it says otherwise. A dashed box
belongs to another chart.

**There is no chart for each age, because the tree hardly uses them.** Only Modular Hull Production, and
Habitat Domes with what follows from them, need an age. Every other branch, the ship systems among them,
is open from the Stone Age. What an age opens is [goods](#the-goods-of-each-age).

## The ages

```mermaid
flowchart TB
    AgeStone["Stone Age<br/>28 goods"]:::age
    AgeCopper["Copper Age<br/>19 goods"]:::age
    AgeBronze["Bronze Age<br/>10 goods"]:::age
    AgeIron["Iron Age<br/>5 goods"]:::age
    AgeClassical["Classical Age<br/>13 goods"]:::age
    AgeMedieval["Medieval Age<br/>8 goods"]:::age
    AgePreindustrial["Pre-industrial Age<br/>10 goods"]:::age
    AgeIndustrial["Industrial Age<br/>40 goods"]:::age
    AgePostindustrial["Post-industrial Age<br/>11 goods"]:::age
    AgeInformation["Information Age<br/>5 goods"]:::age
    AgeAI["AI Age<br/>2 goods"]:::age
    AgeSpace["Space Age<br/>6 goods"]:::age
    AgeSpaceColonisation["Space Colonisation Age<br/>3 goods"]:::age
    AgeSublimation["Sublimation Age<br/>0 goods"]:::age
    AgeStone --> AgeCopper
    AgeCopper --> AgeBronze
    AgeBronze --> AgeIron
    AgeIron --> AgeClassical
    AgeClassical --> AgeMedieval
    AgeMedieval --> AgePreindustrial
    AgePreindustrial --> AgeIndustrial
    AgeIndustrial --> AgePostindustrial
    AgePostindustrial --> AgeInformation
    AgeInformation --> AgeAI
    AgeAI --> AgeSpace
    AgeSpace --> AgeSpaceColonisation
    AgeSpaceColonisation --> AgeSublimation
    SkillYardModularHulls["Modular Hull Production"]:::elsewhere
    SkillHabitatDomes["Habitat Domes"]:::elsewhere
    AgeInformation --> SkillYardModularHulls
    AgeSpaceColonisation --> SkillHabitatDomes
    classDef age fill:#f9e2af,stroke:#b08800,color:#1e1e2e
    classDef elsewhere fill:#ffffff,stroke:#7f849c,color:#4c4f69,stroke-dasharray:5 4
```

## The crafts

Only irrigation and water treatment need another first.

```mermaid
flowchart LR
    SkillMining["Mining"]
    SkillSmelting["Smelting"]
    SkillAgriculture["Agriculture"]
    SkillPharmaceuticals["Pharmaceutical Production"]
    SkillResearch["Research and Education"]
    SkillMining --> SkillClaimMining
    SkillClaimMining["Mining Claim"]:::elsewhere
    SkillSmelting --> SkillClaimRefinery
    SkillClaimRefinery["Claim Refinery"]:::elsewhere
    SkillAgriculture --> SkillIrrigation["Irrigation"] --> SkillWaterTreatment["Water Treatment"]
    SkillConstruction["Construction"]
    SkillAgriculture --> SkillTerraformBiosphere
    SkillTerraformBiosphere["Biosphere Seeding"]:::elsewhere
    SkillPharmaceuticals --> SkillServicePublicMedicine
    SkillServicePublicMedicine["Public Medicine Service"]
    SkillResearch --> SkillServiceEducation
    SkillServiceEducation["Education System"]
    subgraph alone["Nothing depends on these yet"]
        direction LR
        SkillAnimalHusbandry["Animal Husbandry"]
        SkillAnimalProcessing["Animal Processing"]
        SkillFoodProcessing["Food Processing"]
        SkillKilnMaterials["Kiln and Materials Production"]
        SkillChemicalManufacturing["Chemical Manufacturing"]
        SkillMetalworking["Metalworking and Fabrication"]
        SkillPublishing["Papermaking and Publishing"]
        SkillTextiles["Textile Production"]
        SkillPolymers["Polymer Production"]
        SkillFuelRefining["Fuel Refining"]
        SkillAnimalProcessing ~~~ SkillFoodProcessing
        SkillFoodProcessing ~~~ SkillKilnMaterials
        SkillChemicalManufacturing ~~~ SkillMetalworking
        SkillMetalworking ~~~ SkillPublishing
        SkillTextiles ~~~ SkillPolymers
        SkillPolymers ~~~ SkillFuelRefining
    end
    classDef elsewhere fill:#ffffff,stroke:#7f849c,color:#4c4f69,stroke-dasharray:5 4
```

## Ship systems

```mermaid
flowchart LR
    subgraph g0["Shields and weapons"]
        direction LR
        SkillShipShieldsFront["Forward Shield Bank"]
        SkillShipShieldsSide["Beam Shield Bank"]
        SkillShipShieldsRear["Aft Shield Bank"]
        SkillShipGunsFront["Forward Gun Battery"]
        SkillShipGunsRear["Aft Gun Battery"]
        SkillShipLasersFront["Forward Laser Mount"]
        SkillShipLasersRear["Aft Laser Mount"]
    end
    subgraph g1["Sensors, navigation and stealth"]
        direction LR
        SkillShipNavigationComputer["Navigation Computer"]
        SkillShipTraderAI["Trading AI"]
        SkillShipSensorLongRange["Long Range Sensor Array"]
        SkillShipSensorFireControl["Fire Control Array"]
        SkillShipSensorCommercial["Commercial Sensor Array"]
        SkillShipStealthCoating["Stealth Coating"]
        SkillShipEmissionsControl["Emissions Control"]
        SkillShipCountermeasures["Countermeasures"]
    end
    subgraph g2["Drive and attitude"]
        direction LR
        SkillShipEngineThrust["Thrust Drive"]
        SkillShipManoeuvringJets["Manoeuvring Jets"]
        SkillShipAttitudeControl["Attitude Control"]
    end
    subgraph g3["Crew, hold and stores"]
        direction LR
        SkillShipCargoHolds["Cargo Holds"]
        SkillShipFuelBunkers["Fuel Bunkers"]
        SkillShipSalvageRig["Salvage Rig"]
        SkillShipLifeSupport["Life Support"]
        SkillShipAlgaeRecycler["Algae Recycler"]
        SkillShipCrewTraining["Crew Training"]
        SkillShipDamageControl["Damage Control"]
        SkillShipSparesLockers["Spares Lockers"]
    end
    SkillShipShieldsFront --> SkillShipShieldsSide
    SkillShipShieldsFront --> SkillShipShieldsRear
    SkillShipGunsFront --> SkillShipGunsRear
    SkillShipGunsFront --> SkillShipLasersFront
    SkillShipLasersFront --> SkillShipLasersRear
    SkillShipNavigationComputer --> SkillShipTraderAI
    SkillShipSensorLongRange --> SkillShipSensorFireControl
    SkillShipSensorLongRange --> SkillShipSensorCommercial
    SkillShipStealthCoating --> SkillShipEmissionsControl
    SkillShipSensorLongRange --> SkillShipCountermeasures
    SkillShipEngineThrust --> SkillShipManoeuvringJets
    SkillShipManoeuvringJets --> SkillShipAttitudeControl
    SkillShipCargoHolds --> SkillShipSalvageRig
    SkillShipLifeSupport --> SkillShipAlgaeRecycler
    SkillShipCrewTraining --> SkillShipDamageControl
    SkillShipDamageControl --> SkillShipSparesLockers
```

## Yards, lanes, claims and habitats

```mermaid
flowchart LR
    subgraph g0["Shipyards"]
        direction LR
        SkillYardDrydock["Dry Dock"]
        SkillYardOutfitting["Outfitting Lines"]
        SkillYardModularHulls["Modular Hull Production"]
        SkillYardRefitDocks["Refit Docks"]
        SkillYardWarehousing["Warehousing"]
    end
    subgraph g1["Lanes"]
        direction LR
        SkillLaneConvoy["Convoy System"]
        SkillLaneEscortWing["Escort Wing"]
        SkillLaneRouteWard["Route Ward"]
        SkillLaneWardenPatrol["Warden Patrol"]
    end
    subgraph g2["Survey and claims"]
        direction LR
        SkillSurveyDeepRange["Deep Survey"]
        SkillClaimMining["Mining Claim"]
        SkillClaimRefinery["Claim Refinery"]
        SkillClaimExclusive["Exclusive Claim"]
    end
    subgraph g3["Habitats and terraforming"]
        direction LR
        SkillHabitatDomes["Habitat Domes"]
        SkillHabitatClosedLoop["Closed Life Support Loop"]
        SkillTerraformAtmosphere["Atmospheric Works"]
        SkillTerraformBiosphere["Biosphere Seeding"]
    end
    SkillYardOutfitting --> SkillYardDrydock
    SkillYardDrydock --> SkillYardModularHulls
    AgeInformation --> SkillYardModularHulls
    SkillYardOutfitting --> SkillYardRefitDocks
    SkillYardOutfitting --> SkillYardWarehousing
    SkillLaneConvoy --> SkillLaneEscortWing
    SkillLaneConvoy --> SkillLaneRouteWard
    SkillLaneEscortWing --> SkillLaneWardenPatrol
    SkillSurveyDeepRange --> SkillClaimMining
    SkillMining --> SkillClaimMining
    SkillClaimMining --> SkillClaimRefinery
    SkillSmelting --> SkillClaimRefinery
    SkillClaimMining -->|tier 2| SkillClaimExclusive
    AgeSpaceColonisation --> SkillHabitatDomes
    SkillHabitatDomes --> SkillHabitatClosedLoop
    SkillHabitatClosedLoop --> SkillTerraformAtmosphere
    SkillTerraformAtmosphere --> SkillTerraformBiosphere
    SkillAgriculture --> SkillTerraformBiosphere
    AgeInformation["Information Age"]:::elsewhere
    SkillMining["Mining (craft)"]:::elsewhere
    SkillSmelting["Smelting (craft)"]:::elsewhere
    AgeSpaceColonisation["Space Colonisation Age"]:::elsewhere
    SkillAgriculture["Agriculture (craft)"]:::elsewhere
    classDef elsewhere fill:#ffffff,stroke:#7f849c,color:#4c4f69,stroke-dasharray:5 4
```

## Law, trade and piracy

The pink boxes are rivals, the `CleanStanding` group: buying one locks out the other two.

```mermaid
flowchart LR
    subgraph g0["Law"]
        direction LR
        SkillLawAdmiraltyWarrant["Admiralty Warrant"]
        SkillLawPiratePardon["Pirate Pardon"]
        SkillLawTribunal["Trade Tribunal"]
        SkillLawPirateStanding["Standing Among The Crews"]
    end
    subgraph g1["Trade"]
        direction LR
        SkillTradeDockingLicence["Docking Licence"]
        SkillTradeInsurance["Cargo Insurance"]
        SkillTradeFencingNetwork["Fencing Network"]
    end
    subgraph g2["Piracy"]
        direction LR
        SkillPirateRaiderHulls["Raider Hulls"]
        SkillPirateBoardingParties["Boarding Parties"]
        SkillPirateRansomExchange["Ransom Exchange"]
        SkillPirateSafeHarbours["Safe Harbours"]
    end
    SkillLawAdmiraltyWarrant --> SkillLawPiratePardon
    SkillLawAdmiraltyWarrant --> SkillLawTribunal
    SkillTradeDockingLicence --> SkillTradeInsurance
    SkillLawTribunal --> SkillTradeInsurance
    SkillPirateSafeHarbours --> SkillTradeFencingNetwork
    SkillPirateRaiderHulls --> SkillPirateBoardingParties
    SkillPirateBoardingParties --> SkillPirateRansomExchange
    SkillPirateRaiderHulls --> SkillPirateSafeHarbours
    class SkillLawAdmiraltyWarrant,SkillLawPirateStanding,SkillTradeFencingNetwork rival
    classDef rival fill:#f5c2e7,stroke:#b4447e,color:#1e1e2e
```

## What the hosted game uses

The whole tree is played only in the [sandbox](sandbox.md). In the hosted game a company buys its ships'
systems, and its stations' yards, from the [offers](companies.md#upgrades), and a region advances by [public
projects](governance.md), of which there are two so far (`data/tuning/balance.yaml`):

```mermaid
flowchart LR
    ProjectSmeltersGuild["Smelters' guild<br/>3 copper, 3 days"] -->|teaches| SkillSmelting["Smelting"]
    SkillSmelting --> ProjectBronzeMetallurgy["Bronze metallurgy<br/>9 copper, 1 tin, 7 days"]
    ProjectBronzeMetallurgy -->|unlocks| RecipeBronze["Bronze recipe"]
```

## The goods of each age

| Age | Goods | Which |
| --- | --- | --- |
| Stone Age | 28 | Leather hides, Furs, Livestock, Timber, Pottery, Pigments, Drinking Water, Preserved Meat and Fish, Charcoal, Wheat, Barley, Oats, Rice, Slaves, Beans, Lentils, Chickpeas, Peas, Medicinal Herbs, Salt, Lime, Clay, Wheat seeds, Barley seeds, Oat seeds, Rice seeds, Wool, Gems |
| Copper Age | 19 | Bricks, Tools, Flour, Bread, Beer, Wine, Vinegar, Passengers, Copper, Lead, Copper Ore, Gold, Corn seeds, Sorghum seeds, Poppy seeds, Cocoa seeds, Coca seeds, Cotton, Cloth |
| Bronze Age | 10 | Soap, Tin, Bronze, Natron, Tin Ore, Silver, Jewellery, Papyrus, Ink, Scrolls |
| Iron Age | 5 | Prisoners, Iron, Iron Ore, Coins, Diamonds |
| Classical Age | 13 | Sulfur, Cement, Ceramics, Glassware, Antikythera, Astrolabe, Still, Spices, Brass, Fine Art, Parchment, Maths, Books |
| Medieval Age | 8 | Gunpowder, Clock, Compass, Sugar, Tea, Antimony, Chemistry, Paper |
| Pre-industrial Age | 10 | Small Arms, Screws, Tobacco, Microscope, Lenses, Coffee, Coal, Coke, Zinc, Physics |
| Industrial Age | 40 | Heavy Weapons, Sodium Hydroxide, Nitrogen, Phosphorus, Sulfuric Acid, Chlorine, Ammonia, Ethylene, Machinery, Mining Drills, Potash, Urea, LPG, Crude Oil, Natural Gas, Diesel, Wellness Products, Supplements, Tourists, Oxygen, Carbon scrubber cartridge, Basic Medical Supplies, Anesthetics, Analgesics, Nickel, Cobalt, Lithium, Molybdenum, Aluminium, Potassium, Vanadium, Steel, Copper Wire, Graphite, Rubber, Platinum, Palladium, Rhodium, Ruthenium, Radio |
| Post-industrial Age | 11 | Diammonium Phosphate, Reactor Fuel, Home Appliances, Antibiotics, Vaccines, Uranium, Neodymium, Titanium, Plastics, Canola seeds, Solar Panels |
| Information Age | 5 | Graphene, Electronics, Media, Silicon Wafers, Batteries |
| AI Age | 2 | Robots, Processors |
| Space Age | 6 | Reaction mass, Fusion pellets, Deuterium pellets, Pulse units, Liquid Hydrogen, Satellites |
| Space Colonisation Age | 3 | Habitat Module, Water Ice, Helium-3 |
| Sublimation Age | 0 | None |
