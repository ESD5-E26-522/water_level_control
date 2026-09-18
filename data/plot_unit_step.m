data = importdata("./unit_step.csv", " ", 1);


cnt   = data.data(:,1);
level = data.data(:,2);
u     = data.data(:,3);

plot(cnt, level, "b-", "linewidth", 1.5);
hold on;
