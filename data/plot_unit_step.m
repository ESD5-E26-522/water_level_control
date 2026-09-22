clear; clc; close all

%% Load data
data = readtable('unit_step.csv');

cnt = data.cnt;
level = data.level;
u = data.u;

%% Extract first experiment
idx = cnt >= 0 & cnt <= 200;

cnt1 = cnt(idx);
level1 = level(idx);
u1 = u(idx);

%% Remove obvious outliers
level1 = filloutliers(level1,'linear','movmedian',15);

%% Smooth signal
level_smooth = sgolayfilt(level1,3,31);

%% Plot raw vs filtered
figure
plot(cnt1,level1,'.','Color',[0.8 0.8 0.8])
hold on
plot(cnt1,level_smooth,'r','LineWidth',2)
grid on
xlabel('Sample')
ylabel('Level')
legend('Raw','Filtered')

%% Step location
stepIdx = find(diff(u1)>1,1);

fprintf('Step at sample %d\n',cnt1(stepIdx));

%% Remove offset
offset = mean(level_smooth(1:stepIdx-10));
level_rel = level_smooth - offset;

%% Plot step response
figure
plot(cnt1,level_rel,'LineWidth',2)
grid on
xlabel('Sample')
ylabel('Relative Level')

%% Linear fit region
fitStart = 140;
fitEnd = 200;

idxFit = cnt1>=fitStart & cnt1<=fitEnd;

p = polyfit(cnt1(idxFit),level_rel(idxFit),1);

slope = p(1);

hold on
plot(cnt1(idxFit),polyval(p,cnt1(idxFit)), ...
    'r','LineWidth',2)

fprintf('Slope = %.5f level/sample\n',slope);

%% Construct ideal integrator
ideal = zeros(size(cnt1));

afterStep = cnt1 >= 100;

ideal(afterStep) = slope.*(cnt1(afterStep)-100);

%% Compare
figure
plot(cnt1,level_rel,'b','LineWidth',2)
hold on
plot(cnt1,ideal,'r--','LineWidth',2)
grid on
legend('Measured','Ideal Integrator')

%% Difference
d = ideal - level_rel;

figure
plot(cnt1,d,'LineWidth',2)
grid on
xlabel('Sample')
ylabel('Difference')

%% K estimate
K = mean(d(end-20:end));

fprintf('Estimated K = %.4f\n',K)

%% Tau estimate
target = 0.63*K;

iTau = find(d >= target,1);

tau_samples = cnt1(iTau)-100;

fprintf('Tau = %.2f samples\n',tau_samples)

%% If sampling time is known:
Ts = 0.1;   % CHANGE THIS

tau_sec = tau_samples*Ts;

fprintf('Tau = %.2f seconds\n',tau_sec)
=======
