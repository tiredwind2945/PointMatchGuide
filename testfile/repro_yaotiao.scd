<?xml version="1.0" encoding="UTF-8"?>
<SCL xmlns="http://www.iec.ch/61850/2003/SCL" version="2007" revision="B" release="4">
  <Header id="repro_yaotiao" version="1" revision="1" toolID="codex"/>
  <Communication>
    <SubNetwork name="W1" desc="站控层">
      <ConnectedAP iedName="REPRO" apName="S1">
        <Address>
          <P type="IP">127.0.0.1</P>
        </Address>
      </ConnectedAP>
    </SubNetwork>
  </Communication>
  <IED name="REPRO" manufacturer="repro" type="repro">
    <AccessPoint name="S1">
      <Server>
        <LDevice desc="公用" inst="LD0">
          <LN0 desc="逻辑节点0" inst="" lnClass="LLN0" lnType="LN0TYPE">
            <DataSet desc="SP定值" name="dsSP">
              <FCDA doName="VRtg" fc="SP" ldInst="LD0" lnClass="LLN0"/>
            </DataSet>
            <ReportControl bufTime="0" buffered="true" confRev="1" datSet="dsSP"
                           desc="SP报告" indexed="true" intgPd="0" name="brcbSP" rptID="REPROLD0/LLN0.brcbSP">
              <TrgOps dchg="true" dupd="false" period="false" qchg="false"/>
              <OptFields bufOvfl="true" configRef="true" dataRef="true" dataSet="true"
                         entryID="true" reasonCode="true" seqNum="true" timeStamp="true"/>
              <RptEnabled max="8"/>
            </ReportControl>
            <DOI desc="额定电压" name="VRtg">
              <SDI name="setMag">
                <DAI name="f"/>
              </SDI>
            </DOI>
          </LN0>
        </LDevice>
      </Server>
    </AccessPoint>
  </IED>
  <DataTypeTemplates>
    <LNodeType id="LN0TYPE" lnClass="LLN0">
      <DO name="Mod" type="MOD"/>
      <DO name="Beh" type="BEH"/>
      <DO name="Health" type="HEALTH"/>
      <DO name="VRtg" type="ASG"/>
    </LNodeType>
    <DOType cdc="INC" id="MOD">
      <DA name="stVal" bType="Enum" fc="ST" type="ModEnum"/>
      <DA name="q" bType="Quality" fc="ST"/>
      <DA name="t" bType="Timestamp" fc="ST"/>
      <DA name="ctlModel" bType="Enum" fc="CF" type="CtlModels"><Val>status-only</Val></DA>
    </DOType>
    <DOType cdc="INS" id="BEH">
      <DA name="stVal" bType="Enum" fc="ST" type="BehEnum"/>
      <DA name="q" bType="Quality" fc="ST"/>
      <DA name="t" bType="Timestamp" fc="ST"/>
    </DOType>
    <DOType cdc="INS" id="HEALTH">
      <DA name="stVal" bType="Enum" fc="ST" type="HealthEnum"/>
      <DA name="q" bType="Quality" fc="ST"/>
      <DA name="t" bType="Timestamp" fc="ST"/>
    </DOType>
    <DOType cdc="ASG" id="ASG">
      <DA name="setMag" bType="Struct" fc="SP" type="AV"/>
      <DA name="q" bType="Quality" fc="SP"/>
      <DA name="t" bType="Timestamp" fc="SP"/>
    </DOType>
    <DAType id="AV">
      <BDA name="f" bType="FLOAT32"/>
    </DAType>
    <EnumType id="ModEnum">
      <EnumVal ord="1">on</EnumVal>
    </EnumType>
    <EnumType id="BehEnum">
      <EnumVal ord="1">on</EnumVal>
    </EnumType>
    <EnumType id="HealthEnum">
      <EnumVal ord="1">ok</EnumVal>
    </EnumType>
    <EnumType id="CtlModels">
      <EnumVal ord="0">status-only</EnumVal>
      <EnumVal ord="4">sbo-with-enhanced-security</EnumVal>
    </EnumType>
  </DataTypeTemplates>
</SCL>
