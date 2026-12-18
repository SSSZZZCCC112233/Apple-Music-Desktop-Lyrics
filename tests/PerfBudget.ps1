$ErrorActionPreference='Stop'
. "$PSScriptRoot/../tools/Measure.ps1"
if((Get-CpuPercent 48 600 8) -ne 1){throw 'CPU'}
if((Get-CombinedPeak @(@(30,10),@(10,30))) -ne 40){throw 'peak'}
if(!(Test-Budget 1 50 1000 60 5)){throw 'boundary'}
foreach($bad in @(@(1.01,50,1000,60,5),@(1,51,1000,60,5),@(1,50,1001,60,5),@(1,50,1000,61,5),@(1,50,1000,60,5.1),@(1,50,-1,60,5))){
 if(Test-Budget @bad){throw "invalid: $bad"}
}
