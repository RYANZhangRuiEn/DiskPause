#import "Source/Core.h"
int main(void){@autoreleasepool{
 NSDictionary *c=choices();
 printf("P40 APFS volumes: %lu\n",(unsigned long)c.count);
 if(!c.count)return 2;
 [NSUserDefaults.standardUserDefaults registerDefaults:@{@"SelectedVolume":c.allKeys.firstObject}];
 Meter *m=[Meter new];if(![m connect])return 3;
 Sample s=[m sample];printf("IO=%d SMART=%d code=%x\n",s.counters,s.smart,s.code);
 return !s.counters;
}}
